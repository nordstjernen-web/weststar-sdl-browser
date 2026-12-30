#include "Processes.r"
resource 'SIZE' (-1) {
    reserved, ignoreSuspendResumeEvents, reserved, canBackground, needsActivateOnFGSwitch,
    backgroundAndForeground, dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible,
    notHighLevelEventAware, onlyLocalHLEvents, notStationeryAware, dontUseTextEditServices,
    reserved, reserved, reserved,
    64 * 1024 * 1024, 32 * 1024 * 1024
};
