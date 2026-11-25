#include "FlightPanel.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "Flight.h"

namespace fuview {

namespace {

// The pilot's controls as DCS's control indicator draws them: the stick as
// a marker on a cross (roll across; pitch up and down, as seen from above:
// pushed forward it goes up, pulled back down), the throttle on a line to
// its left (full at the top) and the rudder on a line beneath. Small x's
// mark the centres.
void controlIndicator(const fuengine::Controls &c) {
  constexpr float kStick = 132.f, kGap = 12.f, kSide = 22.f; // pixels
  constexpr float kMarker = 9.f; // half a marker's size
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##controls",
                         ImVec2(kSide + kGap + kStick, kStick + kGap + kSide));
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const ImU32 line = IM_COL32(210, 210, 210, 170),
              box = IM_COL32(255, 255, 255, 50),
              mark = IM_COL32(255, 255, 255, 235),
              trim = IM_COL32(255, 190, 60, 235);
  const auto centreMark = [&](ImVec2 p) {
    const float k = 3.5f;
    draw->AddLine({p.x - k, p.y - k}, {p.x + k, p.y + k}, line, 1.5f);
    draw->AddLine({p.x - k, p.y + k}, {p.x + k, p.y - k}, line, 1.5f);
  };
  const auto marker = [&](ImVec2 p) {
    draw->AddRectFilled({p.x - kMarker, p.y - kMarker},
                        {p.x + kMarker, p.y + kMarker}, box);
    const float k = 4.5f;
    draw->AddQuad({p.x, p.y - k}, {p.x + k, p.y}, {p.x, p.y + k},
                  {p.x - k, p.y}, mark, 1.5f);
  };

  // The stick.
  const float x0 = at.x + kSide + kGap, y0 = at.y, x1 = x0 + kStick,
              y1 = y0 + kStick;
  const ImVec2 centre((x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
  const float reach = kStick * 0.5f - kMarker; // markers stay inside
  draw->AddLine({x0, centre.y}, {x1, centre.y}, line);
  draw->AddLine({centre.x, y0}, {centre.x, y1}, line);
  centreMark(centre);
  // The trim: a tick across the pitch axis, where it holds the elevator
  // (nose up is down, as the stick pulled back).
  const float ty = centre.y + std::clamp(c.trim, -1.f, 1.f) * reach;
  draw->AddLine({centre.x - 9.f, ty}, {centre.x + 9.f, ty}, trim, 2.f);
  marker({centre.x + std::clamp(c.roll, -1.f, 1.f) * reach,
          centre.y + std::clamp(c.pitch, -1.f, 1.f) * reach});

  // The throttle: idle at the bottom, full at the top.
  const float tx = at.x + kSide * 0.5f, low = y1 - kMarker, high = y0 + kMarker;
  draw->AddLine({tx, y0}, {tx, y1}, line);
  draw->AddLine({tx - 6.f, high}, {tx + 6.f, high}, line);
  draw->AddLine({tx - 6.f, low}, {tx + 6.f, low}, line);
  marker({tx, low + std::clamp(c.throttle, 0.f, 1.f) * (high - low)});

  // The rudder.
  const float ry = y1 + kGap + kSide * 0.5f;
  draw->AddLine({x0, ry}, {x1, ry}, line);
  centreMark({centre.x, ry});
  marker({centre.x + std::clamp(c.rudder, -1.f, 1.f) * reach, ry});
}

} // namespace

FlightPanel::FlightPanel(SDL_Window *window, SDL_Renderer *renderer)
    : renderer_(renderer) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr; // no imgui.ini next to the binary
  ImGui::StyleColorsDark();
  ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer2_Init(renderer);
}

FlightPanel::~FlightPanel() {
  ImGui_ImplSDLRenderer2_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
}

void FlightPanel::processEvent(const SDL_Event &e) {
  ImGui_ImplSDL2_ProcessEvent(&e);
}

bool FlightPanel::wantsMouse() const {
  return visible && ImGui::GetIO().WantCaptureMouse;
}

bool FlightPanel::wantsKeyboard() const {
  return visible && ImGui::GetIO().WantCaptureKeyboard;
}

void FlightPanel::build(Flight &f, double renderMs, double frameMs) {
  const size_t slot = frames_++ % kHistory;
  renderHistory_[slot] = static_cast<float>(renderMs);
  loadHistory_[slot] = f.now.load / kGameGravity;

  ImGui_ImplSDLRenderer2_NewFrame();
  ImGui_ImplSDL2_NewFrame();
  ImGui::NewFrame();

  // Over the picture, panel or not.
  const char *banner = f.now.crashed       ? "CRASHED  (R restarts)"
                       : f.physics->paused ? "PAUSED  (P)"
                                           : nullptr;
  if (banner) {
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    const float px = ImGui::GetFontSize() * 2.f;
    const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.f, banner);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 at((display.x - size.x) * 0.5f, display.y * 0.25f);
    draw->AddText(font, px, ImVec2(at.x + 2, at.y + 2), IM_COL32(0, 0, 0, 200),
                  banner);
    draw->AddText(font, px, at,
                  f.now.crashed ? IM_COL32(255, 90, 70, 255)
                                : IM_COL32(255, 255, 255, 255),
                  banner);
  }

  if (visible) {
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.7f);
    if (ImGui::Begin("fu_flight  (F1 hides this)", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize)) {
      flight(f);
      physics(f);
      camera(f);
      performance(f, renderMs, frameMs);
      graphics(f);
      if (ImGui::CollapsingHeader("Keys")) {
        ImGui::TextUnformatted(
            "arrows: stick (up pushes forward)   Z / X: rudder\n"
            "= / -: throttle (the glider: airbrakes)\n"
            "1 ... 9, 0: throttle 10 ... 100 %\n"
            "PgUp / PgDn: trim nose up / down (stays)\n"
            "I J K L: look while held   drag: look / turn   wheel: zoom\n"
            "C: view   Home or double-click: look ahead\n"
            "R: restart   P: pause   M: sound   S: screenshot\n"
            "F1: panel   Esc: quit");
      }
    }
    ImGui::End();
  }
  ImGui::Render();
}

void FlightPanel::present() {
  ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer_);
}

void FlightPanel::flight(Flight &f) {
  if (!ImGui::CollapsingHeader("Flight", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  ImGui::TextUnformatted(f.title().c_str());
  const fuengine::EngineInfo engine = f.physics->engine();
  ImGui::SetNextItemWidth(150);
  if (ImGui::BeginCombo("##engine", engine.name.c_str())) {
    for (const fuengine::EngineInfo &e : f.engines.engines()) {
      if (ImGui::Selectable(e.name.c_str(), e.id == engine.id) &&
          e.id != engine.id) {
        try {
          f.physics->switchEngine(e.id); // in mid-air, from where it is
          status_.clear();
        } catch (const std::exception &x) {
          status_ = x.what();
        }
      }
      ImGui::SetItemTooltip("%s", e.description.c_str());
    }
    ImGui::EndCombo();
  } else {
    ImGui::SetItemTooltip("The flight engine: switching takes over in "
                          "mid-air.\n%s",
                          engine.description.c_str());
  }
  ImGui::SameLine();
  if (ImGui::Button("restart")) f.restart();
  ImGui::SetItemTooltip("Back to the start (R).");
  ImGui::SameLine();
  ImGui::Checkbox("pause", &f.physics->paused);

  float timeScale = static_cast<float>(f.physics->timeScale);
  ImGui::SetNextItemWidth(150);
  if (ImGui::SliderFloat("##timescale", &timeScale, 0.1f, 4.f, "time x %.2f",
                         ImGuiSliderFlags_Logarithmic))
    f.physics->timeScale = timeScale;
  ImGui::SameLine();
  bool threaded = f.physics->threaded();
  if (ImGui::Checkbox("own thread", &threaded))
    f.physics->setThreaded(threaded);
  ImGui::SetItemTooltip(
      "Run the physics on a thread of its own (SimulationThread),\n"
      "instead of stepping it from the frame loop.");
  sound(f);
  if (engine.step > 0) {
    if (f.physics->threaded())
      ImGui::Text("fixed step 1/%.0f s, on its own thread", 1.f / engine.step);
    else
      ImGui::Text("fixed step 1/%.0f s, %d this frame", 1.f / engine.step,
                  f.steps);
  }
  if (!status_.empty()) ImGui::TextUnformatted(status_.c_str());
}

void FlightPanel::sound(Flight &f) {
  if (!f.sounds) {
    ImGui::TextDisabled("no sound: the game's SOUNDFX.RES is needed");
    return;
  }
  if (!f.mixer) {
    ImGui::TextDisabled("no sound device");
    return;
  }
  ImGui::Checkbox("sound", &f.sound);
  ImGui::SetItemTooltip(
      "M toggles. As the game plays it: the engine's two loops, each\n"
      "pitched by the RPM it was recorded at and cross-faded around\n"
      "1300 RPM, and the wind, louder with the airspeed (the glider's\n"
      "also higher). The time scale pitches the engine.");
  ImGui::SameLine();
  float volume = f.mixer->masterGain();
  ImGui::SetNextItemWidth(150);
  if (ImGui::SliderFloat("##volume", &volume, 0.f, 1.f, "volume %.2f"))
    f.mixer->setMasterGain(volume);
  if (!f.sound || f.physics->paused) return;
  if (f.aircraft != fuengine::kGlider && f.now.rpm > 0)
    ImGui::Text("engine loops: low x %.2f at %.0f%%, high x %.2f at %.0f%%",
                f.engineLoops.lowRate, f.engineLoops.lowGain * 100.f,
                f.engineLoops.highRate, f.engineLoops.highGain * 100.f);
  ImGui::Text("wind: x %.2f at %.0f%%", f.wind.rate, f.wind.gain * 100.f);
}

void FlightPanel::physics(Flight &f) {
  if (!ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  const fuengine::AircraftState &s = f.now;
  const Readout r = f.readout();
  ImGui::Text("t %.1f s, %s", s.time,
              s.crashed    ? "crashed"
              : s.onGround ? "on the ground"
                           : "flying");
  if (r.altimeterFeet)
    ImGui::Text("%.0f m above the ground, altimeter %.0f ft", r.aboveGround,
                *r.altimeterFeet);
  else
    ImGui::Text("%.0f m above the ground", r.aboveGround);
  ImGui::Text("airspeed %.1f m/s (%.0f kt), ground %.1f m/s, climb %+.1f m/s",
              r.airspeed, r.airspeed * 1.9438f, r.groundSpeed, r.climb);
  ImGui::Text("heading %03.0f°, pitch %+.0f°, bank %+.0f°", r.heading, r.pitch,
              r.bank);
  ImGui::Text("angle of attack %+.1f°, sideslip %+.1f°", r.alpha, r.beta);
  ImGui::SetItemTooltip("Sideslip > 0: the air comes from the right.");
  ImGui::Text("turning: pitch %+.0f, roll %+.0f, yaw %+.0f °/s", r.rates.x,
              r.rates.y, -r.rates.z);
  ImGui::SetItemTooltip("Pitching up, rolling right and yawing right are "
                        "positive.");
  ImGui::Text("load %+.2f g (lowest %+.1f, highest %+.1f)", r.load, f.loadMin,
              f.loadMax);
  ImGui::PlotLines("##load", loadHistory_.data(),
                   static_cast<int>(std::min(frames_, kHistory)),
                   static_cast<int>(frames_ % kHistory), "load (g)", -3.f, 9.f,
                   ImVec2(310, 40));
  if (f.aircraft == fuengine::kGlider)
    ImGui::Text("airbrake lever %.0f (127: closed)", s.rpm);
  else
    ImGui::Text("engine %.0f rpm", s.rpm);

  // The controls, and beside them their values and the control surfaces.
  const fuengine::Controls &c = f.controls;
  const bool glider = f.aircraft == fuengine::kGlider;
  controlIndicator(c);
  ImGui::SetItemTooltip(
      "The controls, as DCS shows them: the stick on the cross (pushed\n"
      "forward, the marker goes up), the trim as the orange tick on it,\n"
      "the %s on the left (%s at the top) and the rudder at the\n"
      "bottom.",
      glider ? "airbrake lever" : "throttle", glider ? "closed" : "full");
  ImGui::SameLine();
  ImGui::BeginGroup();
  ImGui::Text("roll     %+.2f", c.roll);
  ImGui::Text("pitch    %+.2f", c.pitch);
  ImGui::Text("trim     %+.2f", c.trim);
  ImGui::Text("rudder   %+.2f", c.rudder);
  ImGui::Text("%s %.2f", glider ? "brakes in" : "throttle ", c.throttle);
  ImGui::Spacing();
  ImGui::TextDisabled("surfaces");
  ImGui::Text("elevator %+.2f", s.elevator);
  ImGui::Text("aileron  %+.2f", s.aileron);
  ImGui::Text("rudder   %+.2f", s.rudder);
  ImGui::EndGroup();
  ImGui::SetItemTooltip("The control surfaces as the game's flight model "
                        "holds them:\naileron and rudder > 0 roll and yaw "
                        "left.");
  ImGui::Text("position %.0f, %.0f, %.0f m", s.position.x, s.position.y,
              s.position.z);
  ImGui::SetItemTooltip("Game metres: x east, y north, z up.");
}

void FlightPanel::camera(Flight &f) {
  if (!ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  for (View v : {View::Chase, View::Orbit, View::Cockpit}) {
    if (ImGui::RadioButton(viewName(v), f.view == v)) f.setView(v);
    ImGui::SameLine();
  }
  ImGui::TextDisabled("(C)");
  switch (f.view) {
  case View::Chase:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chasedistance", &f.chaseDistance, 6.f, 500.f,
                       "%.0f m behind", ImGuiSliderFlags_Logarithmic);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chasepitch", &f.chasePitch, -89.f, 89.f,
                       "%.0f° above");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chaselook", &f.chaseLook, -180.f, 180.f,
                       "turned %+.0f°");
    break;
  case View::Orbit:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbitdistance", &f.orbitDistance, 6.f, 5000.f,
                       "%.0f m away", ImGuiSliderFlags_Logarithmic);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbitpitch", &f.orbitPitch, -89.f, 89.f,
                       "%.0f° above");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbityaw", &f.orbitYaw, -180.f, 540.f,
                       "around %.0f°");
    break;
  case View::Cockpit:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##lookyaw", &f.lookYaw, -180.f, 180.f, "look %+.0f°");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##lookpitch", &f.lookPitch, -90.f, 90.f, "%+.0f° up");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##fov", &f.fov, 20.f, 110.f, "field %.0f°");
    if (f.panel) {
      ImGui::SameLine();
      ImGui::Checkbox("needles", &f.needles);
    }
    if (f.cockpit.positions.empty()) {
      ImGui::SameLine();
      ImGui::TextDisabled("(no cockpit model)");
    }
    // The head the engine swings with the g (fu1995, simple; else zero).
    ImGui::Checkbox("head moves with g", &f.headMotion);
    ImGui::SameLine();
    ImGui::TextDisabled("%+.1f cm right  %+.1f cm up", f.now.head.x * 100.f,
                        f.now.head.z * 100.f);
    break;
  }
  if (ImGui::Button("look ahead")) f.lookAhead();
  ImGui::SameLine();
  if (ImGui::Button("screenshot")) status_ = "wrote " + f.screenshot();
}

void FlightPanel::performance(Flight &f, double renderMs, double frameMs) {
  if (!ImGui::CollapsingHeader("Performance")) return;
  const FrameStats &st = f.renderer.stats();
  ImGui::Text("%dx%d: render %.1f ms, frame %.1f ms (%.0f fps)",
              f.renderer.width(), f.renderer.height(), renderMs, frameMs,
              frameMs > 0 ? 1000.0 / frameMs : 0.0);
  const size_t n = std::min(frames_, kHistory);
  float peak = 1.f;
  for (size_t i = 0; i < n; ++i) peak = std::max(peak, renderHistory_[i]);
  char overlay[48];
  std::snprintf(overlay, sizeof overlay, "render ms, peak %.0f", peak);
  ImGui::PlotLines("##render", renderHistory_.data(), static_cast<int>(n),
                   static_cast<int>(frames_ % kHistory), overlay, 0.f,
                   peak * 1.1f, ImVec2(310, 40));
  ImGui::Text("%zu triangles, %d tiles drawn, %d culled", st.triangles,
              st.tilesDrawn, st.tilesCulled);

  std::string levels = "tiles per level:";
  for (size_t lod = 0; lod < f.area->lodCount(); ++lod)
    levels += " " + std::to_string(st.tilesPerLod[lod]);
  ImGui::TextUnformatted(levels.c_str());

  if (const double t = ImGui::GetTime(); t >= cpuDue_) {
    cpuDue_ = t + 0.25;
    if (const CpuSample s = cpu_.take(); s.valid) {
      cpuNow_ = s;
      cpuHistory_[cpuSamples_ % kHistory] = s.process;
      ++cpuSamples_;
    }
  }
  if (!cpuNow_.cores.empty()) {
    const float cores = static_cast<float>(cpuNow_.cores.size());
    ImGui::Text("CPU %.1f of %.0f cores, %d threads", cpuNow_.process, cores,
                cpuNow_.threads);
    const size_t cn = std::min(cpuSamples_, kHistory);
    std::snprintf(overlay, sizeof overlay, "cores busy, %.1f now",
                  cpuNow_.process);
    ImGui::PlotLines("##cpu", cpuHistory_.data(), static_cast<int>(cn),
                     static_cast<int>(cpuSamples_ % kHistory), overlay, 0.f,
                     cores, ImVec2(310, 40));
    ImGui::PlotHistogram("##cores", cpuNow_.cores.data(),
                         static_cast<int>(cpuNow_.cores.size()), 0,
                         "each core, 0 to 100%", 0.f, 1.f, ImVec2(310, 40));
    ImGui::SetItemTooltip("The whole machine, not just this program: that is "
                          "what /proc/stat counts.");
    ImGui::Text("  main (draws)      %5.2f", cpuNow_.main);
    for (const ThreadLoad &t : cpuNow_.named) {
      char label[32];
      std::snprintf(label, sizeof label, "%s x%d", t.name.c_str(), t.count);
      ImGui::Text("  %-17s %5.2f", label, t.load);
    }
    if (cpuNow_.workerCount) {
      char label[32];
      std::snprintf(label, sizeof label, "unnamed x%d", cpuNow_.workerCount);
      ImGui::Text("  %-17s %5.2f", label, cpuNow_.workers);
      ImGui::SetItemTooltip("Threads nobody named: the renderer's pool and "
                           "OpenMP's. Naming them is a gfx1993 change.");
    }
  }
}

void FlightPanel::graphics(Flight &f) {
  if (!ImGui::CollapsingHeader("Graphics")) return;
  RenderOptions &r = f.render;
  ImGui::Checkbox("lighting", &r.lighting);
  ImGui::SameLine();
  ImGui::Checkbox("textures", &r.textures);
  ImGui::SameLine();
  ImGui::Checkbox("wireframe", &r.wireframe);
  ImGui::SameLine();
  ImGui::Checkbox("sky", &r.sky);
  ImGui::Checkbox("frustum culling", &r.culling);
  ImGui::SameLine();
  ImGui::Checkbox("tint levels", &r.showLods);
  ImGui::SetNextItemWidth(310);
  ImGui::SliderFloat("##lodDistance", &r.lodDistance, 0.05f, 16.f,
                     "full detail within %.2f tiles",
                     ImGuiSliderFlags_Logarithmic);
  ImGui::Checkbox("mirror beyond edges", &r.mirror);
  ImGui::SetItemTooltip("As the game does: the area goes on reflected.");
  if (r.mirror) {
    ImGui::SameLine();
    ImGui::Checkbox("haze", &r.haze);
    ImGui::SameLine();
    ImGui::Checkbox("tint copies", &r.showMirrors);
    ImGui::SetNextItemWidth(310);
    ImGui::SliderInt("##mirrorRadius", &r.mirrorRadius, 1, 16,
                     "window: %d cells each side");
  }
}

} // namespace fuview
