#pragma once
#include "higgs_contracts/higgsnativeinterop.h"
#include <atomic>

namespace PlanckSynergy {
    // Installed at PostPostLoad and immutable thereafter. HIGGS remains loaded
    // for PLANCK's lifetime, just as with the existing official001 dependency.
    using HandPartResolver=HIGGS_HandStatus(HIGGS_HAND_CALL*)(uint64_t,HIGGS_HandPartAttribution*);
    inline std::atomic<HandPartResolver> handPartResolver{nullptr};

    inline bool InstallHandPartResolver(const HIGGS_HandPartsNativeInterface& api){
        if(api.structSize!=sizeof(api)||api.abiVersion!=HIGGS_HAND_PARTS_NATIVE_ABI_VERSION||!api.ResolveBody)return false;
        // A valid early table can have capabilities zero until HIGGS's first
        // native maintenance. ResolveBody then returns NOT_READY; retry on use.
        handPartResolver.store(api.ResolveBody,std::memory_order_release);return true;
    }

    inline uint32_t ResolvePhysicalHandPart(uintptr_t borrowedBody) noexcept {
        const auto resolve=handPartResolver.load(std::memory_order_acquire);
        if(!resolve||!borrowedBody)return 0;
        HIGGS_HandPartAttribution result{};result.structSize=sizeof(result);
        try{if(resolve(static_cast<uint64_t>(borrowedBody),&result)!=HIGGS_HAND_OK)return 0;}catch(...){return 0;}
        if(result.structSize!=sizeof(result)||(result.physicalHand!=HIGGS_HAND_LEFT&&result.physicalHand!=HIGGS_HAND_RIGHT)||
            !result.epoch||!result.bodyGeneration||!result.partId||!result.setId||!result.owner)return 0;
        return result.physicalHand;
    }

    // Stack-local to one borrowed pair. Bodies rejected by the layer/held
    // check need no HIGGS lookup. Cache both positive and negative answers
    // until this pair is finished so admission and handedness cannot disagree.
    class HandPartContactScope {
    public:
        HandPartContactScope(uintptr_t first,uintptr_t second) noexcept : first_{first},second_{second} {}
        HandPartContactScope(const HandPartContactScope&)=delete;
        HandPartContactScope& operator=(const HandPartContactScope&)=delete;

        uint32_t PhysicalHand(uintptr_t body) noexcept {
            if (!body) return 0;
            if (body==first_.key) return first_.Read();
            if (body==second_.key) return second_.Read();
            return 0;
        }

    private:
        struct Part {
            uintptr_t key;
            uint32_t side=UINT32_MAX;

            uint32_t Read() noexcept {
                if (side==UINT32_MAX) side=ResolvePhysicalHandPart(key);
                return side;
            }
        };
        Part first_,second_;
    };
}
