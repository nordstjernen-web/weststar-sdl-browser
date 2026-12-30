#include "Processes.r"
resource 'SIZE' (-1) {
    reserved, ignoreSuspendResumeEvents, reserved, canBackground, needsActivateOnFGSwitch,
    backgroundAndForeground, dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible,
    notHighLevelEventAware, onlyLocalHLEvents, notStationeryAware, dontUseTextEditServices,
    reserved, reserved, reserved,
    16 * 1024 * 1024, 8 * 1024 * 1024
};
