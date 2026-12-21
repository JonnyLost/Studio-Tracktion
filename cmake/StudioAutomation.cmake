# Keep Tracktion's native recording, glide, simplification and loop handling.
# Studio arms one parameter, whereas upstream Write punches in every curve
# on a track and switches that whole track to Latch on gesture release.
function(studio_record_hook file marker original replacement)
    set(path "${TRACKTION_ROOT}/modules/tracktion_engine/model/automation/tracktion_${file}")
    file(READ "${path}" content)
    string(FIND "${content}" "${marker}" patched)
    if(NOT patched EQUAL -1)
        return()
    endif()
    string(FIND "${content}" "${original}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Pinned Tracktion recording hook changed in ${file} (${marker})")
    endif()
    string(REPLACE "${original}" "${replacement}" content "${content}")
    file(WRITE "${path}" "${content}")
endfunction()

studio_record_hook(AutomationRecordManager.h "studioRecordingMode" [=[    bool isReadingAutomation() const noexcept;]=]
[=[    bool isReadingAutomation() const noexcept;

    // Optional message-thread policy. Empty retains upstream track modes.
    std::function<AutomationMode (const AutomatableParameter&)> studioRecordingMode;]=])
studio_record_hook(AutomatableParameter.cpp "studioRecordingMode" [=[AutomationMode getAutomationMode (const AutomatableParameter& ap)
{]=] [=[AutomationMode getAutomationMode (const AutomatableParameter& ap)
{
    if (auto& mode = ap.getEdit().getAutomationRecordManager().studioRecordingMode)
        return mode (ap);]=])
studio_record_hook(AutomationRecordManager.cpp "STUDIO_ARMED_WRITE" [=[                for (auto p : getAllPlugins (edit, false))
                    if (auto t = p->getOwnerTrack())
                        if (t->automationMode == AutomationMode::write)]=]
[=[                // STUDIO_ARMED_WRITE includes a newly armed empty lane.
                if (edit.getAutomationRecordManager().studioRecordingMode)
                {
                    for (auto p : getAllPlugins (edit, false))
                        for (auto ap : p->getAutomatableParameters())
                            if (getAutomationMode (*ap) == AutomationMode::write && ! isParameterRecording (ap))
                                punchInWriteParam (*ap);
                    return;
                }

                for (auto p : getAllPlugins (edit, false))
                    if (auto t = p->getOwnerTrack())
                        if (t->automationMode == AutomationMode::write)]=])
studio_record_hook(AutomationRecordManager.cpp "STUDIO_KEEP_TRACK_MODE"
[=[                if (autoParamData.mode == AutomationMode::write)]=]
[=[                // STUDIO_KEEP_TRACK_MODE
                if (autoParamData.mode == AutomationMode::write && ! edit.getAutomationRecordManager().studioRecordingMode)]=])
studio_record_hook(AutomationRecordManager.cpp "STUDIO_HOLD_WRITE"
[=[                                case write:
                                {
                                    punchOut (param, false);]=]
[=[                                case write:
                                {
                                    // STUDIO_HOLD_WRITE until disarmed or transport stops.
                                    if (edit.getAutomationRecordManager().studioRecordingMode)
                                        break;
                                    punchOut (param, false);]=])
