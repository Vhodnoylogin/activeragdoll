#include <vector>
#include <cstring>

#include "config.h"
#include "pluginapi.h"
#include "hit_scopes.h"
#include "version.h"
#include "synergy_runtime.h"
#include "planck_actor_pose.h"

PlanckActorPoseAPI* GetActorPoseAPI();

using namespace PlanckPluginAPI;

static_assert(sizeof(PlanckApiRequest) == sizeof(PlanckGetApiFn));
// Interface classes are stored statically
PlanckInterface001 g_interface001;

// Constructs and returns an API of the revision number requested
void *GetApi(unsigned int revisionNumber) {
    switch (revisionNumber) {
    case PLANCK_QUERY_ACTOR_POSE: return GetActorPoseAPI();
    case PLANCK_QUERY_LEGACY_001:	_MESSAGE("Interface revision 1 requested"); return &g_interface001;
    case PLANCK_QUERY_SYNERGY: return const_cast<PlanckSynergyAPI*>(PlanckSynergy::GetAPI());
    case PLANCK_QUERY_PHYSICAL_INTEROP: return const_cast<PlanckPhysicalInteropAPI*>(PlanckSynergy::GetPhysicalInteropAPI());
    case PLANCK_QUERY_DRIVE: return const_cast<PlanckDriveAPI*>(PlanckSynergy::GetDriveAPI());
    case PLANCK_QUERY_COMPOUND_GEOMETRY: return const_cast<PlanckCompoundGeometryAPI*>(PlanckSynergy::GetCompoundGeometryAPI());
    case PLANCK_QUERY_CONTACTS: return const_cast<PlanckContactsAPI*>(PlanckSynergy::GetContactsAPI());
    case PLANCK_QUERY_HIT_APPLICATION: return const_cast<PlanckHitApplicationAPI*>(PlanckSynergy::GetHitApplicationAPI());
    }
    return nullptr;
}

// Handles skse mod messages requesting to fetch API functions from PLANCK
void PlanckPluginAPI::ModMessageHandler(SKSEMessagingInterface::Message *message) {
    if (!message || message->type != PLANCK_SKSE_GET_INTERFACE ||
        !message->data || message->dataLen < sizeof(PlanckApiRequest))
        return;
    const PlanckApiRequest reply{GetApi};
    std::memcpy(message->data, &reply, sizeof(reply));
    _MESSAGE("Provided PLANCK plugin interface to \"%s\"", message->sender ? message->sender : "<unknown>");
}

// PLANCK build numbers are made up as follows: V01.00.05.00
constexpr int planckBuildNumber = ACTIVERAGDOLL_VERSION_MAJOR * 1000000 + ACTIVERAGDOLL_VERSION_MINOR * 10000 + ACTIVERAGDOLL_VERSION_PATCH * 100 + ACTIVERAGDOLL_VERSION_BETA;

// Fetches the PLANCK version number
unsigned int PlanckInterface001::GetBuildNumber() {
    return planckBuildNumber;
}

bool PlanckInterface001::Deprecated1(const std::string_view &name, double &out) {
    return Config::GetSettingDouble(name, out);
}

bool PlanckInterface001::Deprecated2(const std::string &name, double val) {
    return Config::SetSettingDouble(name, val);
}

bool PlanckInterface001::GetSettingDouble(const char *name, double &out) {
    return Config::GetSettingDouble(name, out);
}

bool PlanckInterface001::SetSettingDouble(const char *name, double val) {
    return Config::SetSettingDouble(name, val);
}

void PlanckInterface001::AddIgnoredActor(Actor *actor) {
    std::scoped_lock lock(ignoredActorsLock);
    ignoredActors.insert(actor);
}

void PlanckInterface001::RemoveIgnoredActor(Actor *actor) {
    std::scoped_lock lock(ignoredActorsLock);
    ignoredActors.erase(actor);
}

void PlanckInterface001::AddAggressionIgnoredActor(Actor *actor) {
    std::scoped_lock lock(aggressionIgnoredActorsLock);
    aggressionIgnoredActors.insert(actor);
}

void PlanckInterface001::RemoveAggressionIgnoredActor(Actor *actor) {
    std::scoped_lock lock(aggressionIgnoredActorsLock);
    aggressionIgnoredActors.erase(actor);
}

void PlanckInterface001::SetAggressionLowTopic(Actor *actor, TESTopic *topic) {
    std::scoped_lock lock(aggressionTopicsLock);
    if (topic) {
        lowAggressionTopics[actor] = topic;
    }
    else {
        lowAggressionTopics.erase(actor);
    }
}

void PlanckInterface001::SetAggressionHighTopic(Actor *actor, TESTopic *topic) {
    std::scoped_lock lock(aggressionTopicsLock);
    if (topic) {
        highAggressionTopics[actor] = topic;
    }
    else {
        highAggressionTopics.erase(actor);
    }
}

void PlanckInterface001::AddRagdollCollisionIgnoredActor(Actor *actor) {
    std::scoped_lock lock(ragdollCollisionIgnoredActorsLock);
    ragdollCollisionIgnoredActors.insert(actor);
}

void PlanckInterface001::RemoveRagdollCollisionIgnoredActor(Actor *actor) {
    std::scoped_lock lock(ragdollCollisionIgnoredActorsLock);
    ragdollCollisionIgnoredActors.erase(actor);
}

bool PlanckInterface001::IsRagdollCollisionIgnored(TESObjectREFR *actor) {
    std::scoped_lock lock(ragdollCollisionIgnoredActorsLock);
    return ragdollCollisionIgnoredActors.find(actor) != ragdollCollisionIgnoredActors.end();
}

PlanckHitData PlanckInterface001::RecordHit(NiAVObject *node, const NiPoint3 &position, const NiPoint3 &velocity, bool isLeft)
{
    PlanckHitData next{};
    if (node) {
        next.node = node;
        next.nodeName = node->m_name;
    }
    next.position = position;
    next.velocity = velocity;
    next.isLeft = isLeft;

    // Prepare the record before locking. Retire the previous node after unlocking.
    std::scoped_lock lock(hitLock);
    if (lastHit) std::swap(*lastHit, next);
    else lastHit.emplace(next);
    return *lastHit;
}

PlanckHitData PlanckInterface001::GetLastHitData()
{
    {
        std::scoped_lock lock(hitLock);
        if (lastHit) return *lastHit;
    }
    return {};
}

TESHitEvent *PlanckInterface001::GetCurrentHitEvent() {
    return HitEventScope::Current();
}
