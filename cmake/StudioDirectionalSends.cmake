# Narrow, idempotent integration hook for the pinned Tracktion source.
# Normal sends remain exactly scalar-only. Fail configure on upstream drift.
function(studio_patch_send path anchor replacement marker)
    file(READ "${path}" text)
    string(FIND "${text}" "${marker}" done)
    if(NOT done EQUAL -1)
        return()
    endif()
    string(FIND "${text}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Pinned Tracktion directional-send anchor changed: ${path}")
    endif()
    string(REPLACE "${anchor}" "${replacement}" text "${text}")
    file(WRITE "${path}" "${text}")
endfunction()
set(aux "${TRACKTION_ROOT}/modules/tracktion_engine/plugins/internal/tracktion_AuxSend.h")
studio_patch_send("${aux}" [=[    int getBusNumber() const]=] [=[    virtual float studioWetBalance() const noexcept { return 0.0f; } // STUDIO_WET_BALANCE_V1
    int getBusNumber() const]=] "STUDIO_WET_BALANCE_V1")
set(node "${TRACKTION_ROOT}/modules/tracktion_engine/playback/graph/tracktion_AuxSendNode.h")
studio_patch_send("${node}" [=[    NodeProperties getNodeProperties() override;]=] [=[    // STUDIO_WET_BALANCE_NODE_V1: callback is read only on the wet branch.
    std::function<float()> studioWetBalanceFunction() override
    {
        return [this] { return sendPlugin.studioWetBalance(); };
    }
    NodeProperties getNodeProperties() override;]=] "STUDIO_WET_BALANCE_NODE_V1")
set(graph "${TRACKTION_ROOT}/modules/tracktion_graph/tracktion_graph/tracktion_TestNodes.h")
studio_patch_send("${graph}" [=[    std::function<float()> getGainFunction()
    {
        return gainFunction;
    }]=] [=[    std::function<float()> getGainFunction()
    {
        return gainFunction;
    }
    virtual std::function<float()> studioWetBalanceFunction() { return {}; } // STUDIO_WET_BALANCE_GRAPH_V1
]=] "STUDIO_WET_BALANCE_GRAPH_V1")
studio_patch_send("${graph}" [=[    GainNode (Node* inputNode, std::function<float()> gainFunc, size_t nodeHashToUse = 0)
        : input (inputNode), gainFunction (std::move (gainFunc)), nodeHash (nodeHashToUse)]=] [=[    GainNode (Node* inputNode, std::function<float()> gainFunc, size_t nodeHashToUse = 0,
              std::function<float()> balanceFunc = {})
        : input (inputNode), gainFunction (std::move (gainFunc)), nodeHash (nodeHashToUse),
          studioBalance (std::move (balanceFunc)) // STUDIO_WET_BALANCE_GAIN_V1
]=] "STUDIO_WET_BALANCE_GAIN_V1")
studio_patch_send("${graph}" [=[        lastGain = gain;
    }

private:
    std::unique_ptr<Node> ownedInput;
    Node* input = nullptr;
    std::function<float()> gainFunction;
    float lastGain = 0.0f;
    size_t nodeHash = 0;
};]=] [=[        lastGain = gain;
        // STUDIO_WET_BALANCE_PROCESS_V1: never modify SendNode's shared dry buffer.
        if (studioBalance && pc.buffers.audio.getNumChannels() == 2)
        {
            const float pan = std::clamp (studioBalance(), -1.0f, 1.0f);
            const auto n = pc.buffers.audio.getNumFrames();
            if (pan != 0.0f || lastStudioBalance != 0.0f)
                for (decltype(pc.buffers.audio.getNumFrames()) i = 0; i < n; ++i)
                {
                    const float p = lastStudioBalance + (pan - lastStudioBalance) * float(i + 1) / float(n);
                    pc.buffers.audio.getSample (0, i) *= 1.0f - std::max (0.0f, p);
                    pc.buffers.audio.getSample (1, i) *= 1.0f + std::min (0.0f, p);
                }
            lastStudioBalance = pan;
        }
    }

private:
    std::unique_ptr<Node> ownedInput;
    Node* input = nullptr;
    std::function<float()> gainFunction;
    float lastGain = 0.0f;
    size_t nodeHash = 0;
    std::function<float()> studioBalance;
    float lastStudioBalance = 0.0f;
};]=] "STUDIO_WET_BALANCE_PROCESS_V1")
studio_patch_send("${graph}" [=[ownedNodes.push_back (makeNode<GainNode> (std::move (sends[(size_t) i]), std::move (gainFunction), returnNodeID));]=] [=[// STUDIO_WET_BALANCE_RETURN_V1
                auto balance = sends[(size_t) i]->studioWetBalanceFunction();
                ownedNodes.push_back (makeNode<GainNode> (std::move (sends[(size_t) i]), std::move (gainFunction), returnNodeID, std::move (balance)));]=] "STUDIO_WET_BALANCE_RETURN_V1")
