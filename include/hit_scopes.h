#pragma once

class Actor;
struct HitData;
struct TESHitEvent;
struct PlanckHitSnapshot;

namespace PlanckPluginAPI {
    struct PlanckHitData;

    // A TESHitEvent is borrowed only by handlers on the dispatching thread.
    // An ordinary nested event must temporarily hide its PLANCK parent.
    class HitEventScope final {
        inline static thread_local TESHitEvent* current = nullptr;
        TESHitEvent* previous;
    public:
        explicit HitEventScope(TESHitEvent* event) noexcept : previous(current) { current = event; }
        ~HitEventScope() { current = previous; }
        HitEventScope(const HitEventScope&) = delete;
        HitEventScope& operator=(const HitEventScope&) = delete;
        static TESHitEvent* Current() noexcept { return current; }
    };

    // Active only inside Actor_HitTarget. The 001 record is always available.
    // A synergy snapshot is optional, including when no consumer is registered.
    class MeleeApplicationScope final {
        inline static thread_local MeleeApplicationScope* current = nullptr;
        MeleeApplicationScope* previous;
        Actor *source, *target;
        bool offhand;
        const PlanckHitData& record;
        const HitData* populated = nullptr;
    public:
        const PlanckHitSnapshot* const hit;
        bool fatal = false;

        MeleeApplicationScope(Actor* s, Actor* t, bool hand, const PlanckHitSnapshot* info,
                              const PlanckHitData& data) noexcept
            : previous(current), source(s), target(t), offhand(hand), record(data), hit(info) {
            current = this;
        }
        ~MeleeApplicationScope() { current = previous; }
        MeleeApplicationScope(const MeleeApplicationScope&) = delete;
        MeleeApplicationScope& operator=(const MeleeApplicationScope&) = delete;

        static MeleeApplicationScope* Take(Actor* s, Actor* t, bool hand, const HitData* fields) noexcept {
            if (!current || current->populated || !fields || current->source != s ||
                current->target != t || current->offhand != hand) return nullptr;
            current->populated = fields;
            return current;
        }

        static const PlanckHitData* FindRecord(const HitData* fields) noexcept {
            if (!fields) return nullptr;
            for (auto* scope = current; scope; scope = scope->previous)
                if (scope->populated == fields) return &scope->record;
            return nullptr;
        }
    };
}
