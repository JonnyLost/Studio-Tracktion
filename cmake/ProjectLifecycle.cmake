# Studio's pinned dependency adaptation. Exact source anchors only.
# Idempotent on the pinned checkout; OFF reverses these exact blocks.
# Never apply to an unfamiliar implementation.
option(STUDIO_OPTIMIZE_PROJECT_XML "Optimize pinned JUCE XML attributes" ON)
option(STUDIO_LIFECYCLE_PROBES "Enable pinned Tracktion save stage probes" ON)
function(studio_replace_dependency_block path enabled old new)
    file(READ "${path}" source)
    string(REPLACE "\r\n" "\n" source "${source}")
    if(enabled)
        set(from "${old}")
        set(to "${new}")
    else()
        set(from "${new}")
        set(to "${old}")
    endif()
    # A replacement can contain its old prefix; detect the full new
    # block before looking for the shorter old anchor.
    string(FIND "${source}" "${new}" patched)
    if((enabled AND NOT patched EQUAL -1) OR (NOT enabled AND patched EQUAL -1))
        if(NOT enabled)
            string(FIND "${source}" "${old}" original)
            if(original EQUAL -1)
                message(FATAL_ERROR "Studio dependency anchor changed: ${path}")
            endif()
        endif()
        return()
    endif()
    string(FIND "${source}" "${from}" first)
    if(first EQUAL -1)
        message(FATAL_ERROR "Studio dependency anchor changed: ${path}")
    endif()
    string(LENGTH "${from}" length)
    math(EXPR after "${first}+${length}")
    string(SUBSTRING "${source}" ${after} -1 tail)
    string(FIND "${tail}" "${from}" duplicate)
    if(NOT duplicate EQUAL -1)
        message(FATAL_ERROR "Ambiguous Studio dependency anchor: ${path}")
    endif()
    string(REPLACE "${from}" "${to}" output "${source}")
    file(WRITE "${path}" "${output}")
    message(STATUS "Studio configured dependency: ${path}")
endfunction()

set(JUCE_XML_OLD [====[void XmlDocument::readQuotedString (String& result)
{
    auto quote = readNextChar();

    while (! outOfData)
    {
        auto c = readNextChar();

        if (c == quote)
            break;

        --input;

        if (c == '&')
        {
            readEntity (result);
        }
        else
        {
            auto start = input;

            for (;;)
            {
                auto character = *input;

                if (character == quote)
                {
                    result.appendCharPointer (start, input);
                    ++input;
                    return;
                }

                if (character == '&')
                {
                    result.appendCharPointer (start, input);
                    break;
                }

                if (character == 0)
                {
                    setLastError ("unmatched quotes", false);
                    outOfData = true;
                    break;
                }

                ++input;
            }
        }
    }
}]====])
set(JUCE_XML_NEW [====[void XmlDocument::readQuotedString (String& result)
{
    // STUDIO NL7.3.9: preserve the existing entity decoder, but do not
    // append thousands of fragments to an ever-growing juce::String.
    // A plain attribute retains the original single-copy fast path.
    const auto quote = readNextChar();
    const auto first = input;
    while (*input != 0 && *input != quote && *input != '&')
        ++input;
    if (*input == quote)
    {
        result.appendCharPointer (first, input);
        ++input;
        return;
    }
    if (*input == 0)
    {
        setLastError ("unmatched quotes", false);
        outOfData = true;
        return;
    }

    MemoryOutputStream decoded;
    decoded << String (first, input);
    while (! outOfData)
    {
        const auto c = readNextChar();
        if (c == quote)
            break;
        if (c == 0)
        {
            setLastError ("unmatched quotes", false);
            break;
        }
        --input;
        if (c == '&')
        {
            String entity;
            readEntity (entity);
            decoded << entity;
        }
        else
        {
            const auto start = input;
            while (*input != 0 && *input != quote && *input != '&')
                ++input;
            if (*input == 0)
            {
                setLastError ("unmatched quotes", false);
                outOfData = true;
                break;
            }
            decoded << String (start, input);
            if (*input == quote)
            {
                ++input;
                break;
            }
        }
    }
    result += decoded.toUTF8();
}]====])

set(TRACKTION_CALLBACK_OLD [====[namespace tracktion::inline engine
{

Edit::GlobalMacros::GlobalMacros]====])
set(TRACKTION_CALLBACK_NEW [====[namespace tracktion::inline engine
{

// STUDIO NL7.3.9: scoped, message-thread lifecycle diagnostics. No audio
// callback instrumentation; null outside an explicitly measured operation.
using StudioLifecycleCallback = void (*) (const juce::String&, double);
static thread_local StudioLifecycleCallback studioLifecycleCallback = nullptr;
StudioLifecycleCallback setStudioLifecycleCallback (StudioLifecycleCallback next)
{
    const auto previous = studioLifecycleCallback;
    studioLifecycleCallback = next;
    return previous;
}
void studioLifecycleMark (const juce::String& stage, double started)
{
    if (studioLifecycleCallback != nullptr)
        studioLifecycleCallback (stage, started);
}

Edit::GlobalMacros::GlobalMacros]====])

set(TRACKTION_FLUSH_OLD [====[    for (auto p : getAllPlugins (*this, true))
        p->flushPluginStateToValueTree();]====])
set(TRACKTION_FLUSH_NEW [====[    for (auto p : getAllPlugins (*this, true))
    {
        if (studioLifecycleCallback == nullptr)
        {
            p->flushPluginStateToValueTree();
            continue;
        }
        const auto started = juce::Time::getMillisecondCounterHiRes();
        p->flushPluginStateToValueTree();
        studioLifecycleMark ("Save detail: plugin flush " + p->getName(), started);
    }]====])

set(TRACKTION_DECLARATION_OLD [====[namespace tracktion::inline engine
{

struct ThreadedEditFileWriter]====])
set(TRACKTION_DECLARATION_NEW [====[namespace tracktion::inline engine
{

void studioLifecycleMark (const juce::String&, double);

struct ThreadedEditFileWriter]====])

set(TRACKTION_WRITE_OLD [====[            edit.flushState();

            if (editSnapshot != nullptr)
                editSnapshot->setState (edit.state, edit.getLength());

            if (auto xml = edit.state.createXml())
                ok = xml->writeTo (file);]====])
set(TRACKTION_WRITE_NEW [====[            auto started = juce::Time::getMillisecondCounterHiRes();
            edit.flushState();
            studioLifecycleMark ("Save detail: full edit state flush", started);

            started = juce::Time::getMillisecondCounterHiRes();
            if (editSnapshot != nullptr)
                editSnapshot->setState (edit.state, edit.getLength());
            studioLifecycleMark ("Save detail: snapshot state", started);

            started = juce::Time::getMillisecondCounterHiRes();
            auto xml = edit.state.createXml();
            studioLifecycleMark ("Save detail: ValueTree to XML", started);
            started = juce::Time::getMillisecondCounterHiRes();
            if (xml != nullptr)
                ok = xml->writeTo (file);
            studioLifecycleMark ("Save detail: XML file write", started);]====])

set(TRACKTION_SNAPSHOT_OLD [====[        if (editSnapshot != nullptr)
            editSnapshot->refreshCacheAndNotifyListeners();

        if (! tempFile.moveFileTo (editFile))]====])
set(TRACKTION_SNAPSHOT_NEW [====[        const auto snapshotStarted = juce::Time::getMillisecondCounterHiRes();
        if (editSnapshot != nullptr)
            editSnapshot->refreshCacheAndNotifyListeners();
        studioLifecycleMark ("Save detail: refresh snapshot cache", snapshotStarted);

        if (! tempFile.moveFileTo (editFile))]====])

set(xml_source "${TRACKTION_ROOT}/modules/juce/modules/juce_core/xml/juce_XmlDocument.cpp")
set(edit_source "${TRACKTION_ROOT}/modules/tracktion_engine/model/edit/tracktion_Edit.cpp")
set(ops_source "${TRACKTION_ROOT}/modules/tracktion_engine/model/edit/tracktion_EditFileOperations.cpp")
studio_replace_dependency_block("${xml_source}" "${STUDIO_OPTIMIZE_PROJECT_XML}" "${JUCE_XML_OLD}" "${JUCE_XML_NEW}")
foreach(block TRACKTION_CALLBACK TRACKTION_FLUSH)
    studio_replace_dependency_block("${edit_source}" "${STUDIO_LIFECYCLE_PROBES}" "${${block}_OLD}" "${${block}_NEW}")
endforeach()
foreach(block TRACKTION_DECLARATION TRACKTION_WRITE TRACKTION_SNAPSHOT)
    studio_replace_dependency_block("${ops_source}" "${STUDIO_LIFECYCLE_PROBES}" "${${block}_OLD}" "${${block}_NEW}")
endforeach()
