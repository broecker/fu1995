#pragma once

#include <memory>
#include <string>

#include "fuengine/FlightEngine.h"
#include "fuengine/Fu1995Model.h"
#include "fufixed/Fixed16.h"

namespace fuview {
class GameFiles;
}

namespace fuengine {

// Flight Unlimited's own flight model, ported from FLIGHT.EXE (see
// docs/FLIGHT_MODEL.md), in the game's 16.16 fixed point and its fixed step
// of 0x7AE / 65536 s.
//
// Its parameters come from the player's own game: a parameters file made from
// its FLIGHT.EXE (createParametersFile), or from a memory dump of the running
// game (research/oracle/fu1995_params); both give the same file. No
// parameters are in the repository. Without the file the aircraft
// does not fly (state().crashed is set and parametersError() says why).
//
// The undercarriage is not ported yet: touching the ground ends the flight.
class Fu1995Engine : public FlightEngine {
public:
  static constexpr const char *kId = "fu1995";
  static constexpr int32_t kStepRaw = 0x7AE;

  // Where the parameters file is: by default $FU1995_PARAMS, else
  // "fu1995.params" in the working directory.
  static void setParametersFile(std::string path);
  static std::string parametersFile();
  // Makes the parameters file from the game's FLIGHT.EXE. True if there is
  // one now that wasn't there; a file that exists is never touched. Throws
  // std::runtime_error if it can't be made.
  static bool createParametersFile(const fuview::GameFiles &game);
  // Reads one aircraft's parameters from a parameters file.
  static bool loadParameters(const std::string &path, Aircraft aircraft,
                             fu1995::Parameters<fufixed::Fixed16> &out,
                             std::string *error = nullptr);

  const EngineInfo &info() const override;
  void reset(const AircraftSetup &setup, const AircraftState &start) override;
  void step(const Controls &controls, float dt) override;
  const AircraftState &state() const override { return state_; }

  const std::string &parametersError() const { return error_; }
  const fu1995::Model<fufixed::Fixed16> &model() const { return *model_; }

  // A model's state as this engine publishes it: all of AircraftState but
  // the time, onGround and crashed.
  static void stateOf(const fu1995::Model<fufixed::Fixed16> &m,
                      AircraftState &state);

private:
  void publish();

  std::unique_ptr<fu1995::Model<fufixed::Fixed16>> model_ =
      std::make_unique<fu1995::Model<fufixed::Fixed16>>();
  std::shared_ptr<const World> world_;
  AircraftState state_;
  std::string error_;
  bool ready_ = false;
};

} // namespace fuengine
