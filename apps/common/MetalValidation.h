#pragma once
// Metal API validation in our own programs (plan F13 Task 5). Metal reads its settings from the environment when the first
// device is created, and in the mode `assert` a wrong call aborts the process. (In the mode `nslog` Metal goes on with the
// wrong call and crashes: docs/spikes/f13-metal-runner.json, validation.api, 6 of 6 results.)

namespace eng::app {

// Call it before the first MTLDevice of the process. validation == true: sets MTL_DEBUG_LAYER=1,
// MTL_DEBUG_LAYER_ERROR_MODE=assert and MTL_DEBUG_LAYER_WARNING_MODE=nslog unless they are set already, and installs a
// SIGABRT handler that ends the process with exit code 4. The handler cannot tell a validation assert from another abort;
// its text says so. validation == false: does nothing.
void prepareMetalValidation(bool validation);

// The negative test of the above: draws without a pipeline on a device of its own. Does not return when the validation
// works; otherwise the exit code: 3 = no Metal device, 1 = the wrong call was not reported.
int metalValidationSelfTest();

} // namespace eng::app
