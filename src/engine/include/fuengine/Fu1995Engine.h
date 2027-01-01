#pragma once

#include <memory>
#include <string>

#include "fuengine/FlightEngine.h"
#include "fuengine/Fu1995Model.h"
#include "fufixed/Fixed16.h"

namespace fu {
class GameFiles;
}

namespace fuengine {

// Flight Unlimited's own flight model, ported from FLIGHT.EXE (see
// docs/FLIGHT_MODEL.md), in the game's 16.16 fixed point and its fixed step
// of 0x7AE / 65536 s.
//
// Its parameters come from the player's own game: setGame works them out from
// its FLIGHT.EXE, in memory. A parameters file, made from a memory dump of
// the running game (research/oracle/fu1995_params), can be used instead. No
// parameters are in the repository. Without them the aircraft does not fly
// (state().crashed is set and parametersError() says why).
//
// A flight that starts standing on the ground first settles on its wheels for
// 10 s of the model, as in the game, and its brakes hold until the throttle is
// opened. The nose touching the ground stops the engine; it runs again when
// the throttle is moved.
class Fu1995Engine : public FlightEngine {
public:
  static constexpr const char *kId = "fu1995";
  static constexpr int32_t kStepRaw = 0x7AE;

  // Takes the parameters of all aircraft from the game's FLIGHT.EXE, for
  // every engine reset from now on. Throws std::runtime_error if it can't.
  // Not to be called while an engine is being reset on another thread.
  static void setGame(const fu::GameFiles &game);
  // A parameters file to use instead of the game's; $FU1995_PARAMS is the
  // same. "" for none.
  static void setParametersFile(std::string path);
  // An aircraft's parameters: from the file if one was named, else from the
  // game. False, with the reason, if there are none.
  static bool findParameters(Aircraft aircraft,
                             fu1995::Parameters<fufixed::Fixed16> &out,
                             std::string *error = nullptr);
  // Reads one aircraft's parameters from a parameters file, or from the
  // contents of one (`name` is for the error).
  static bool loadParameters(const std::string &path, Aircraft aircraft,
                             fu1995::Parameters<fufixed::Fixed16> &out,
                             std::string *error = nullptr);
  static bool parseParameters(fu::ByteView file, const std::string &name,
                              Aircraft aircraft,
                              fu1995::Parameters<fufixed::Fixed16> &out,
                              std::string *error = nullptr);

  const EngineInfo &info() const override;
  void reset(const AircraftSetup &setup, const AircraftState &start) override;
  void step(const Controls &controls, float dt) override;
  const AircraftState &state() const override { return state_; }
  void setBreakups(const Breakups &breakups) override;

  const std::string &parametersError() const { return error_; }
  // Its x and y count from origin().
  const fu1995::Model<fufixed::Fixed16> &model() const { return *model_; }

  glm::dvec2 origin() const { return origin_; }

  // A model's state as this engine publishes it: all of AircraftState but
  // the time, onGround and crashed; its position from the model's origin.
  static void stateOf(const fu1995::Model<fufixed::Fixed16> &m,
                      AircraftState &state);

private:
  void publish();
  // The model's 16.16 metres end at 32,768, so it counts x and y from a point
  // near the aircraft: a whole number of metres, which changes no result.
  void setOrigin(glm::dvec2 origin);
  void followAircraft();
  // The model's air, from the world and the weather.
  void feelAir(fu1995::Model<fufixed::Fixed16> &m) const;
  void settle();
  void followTow();

  std::unique_ptr<fu1995::Model<fufixed::Fixed16>> model_ =
      std::make_unique<fu1995::Model<fufixed::Fixed16>>();
  std::shared_ptr<const World> world_;
  AircraftState state_;
  Breakups breakups_;
  glm::dvec2 origin_{0.0}; // game metres
  std::string error_;
  bool ready_ = false;
  bool parked_ = false;  // from a start on the ground until the throttle opens
  int closedLever_ = -1; // where the lever was when the nose stopped the
                         // engine; -1: it runs
};

} // namespace fuengine
