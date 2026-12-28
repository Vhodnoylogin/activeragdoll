#ifndef PLANCK_PHYSICAL_INTEROP_H
#define PLANCK_PHYSICAL_INTEROP_H
#include "planck_synergy.h"
#pragma pack(push,8)
#ifdef __cplusplus
extern "C" {
#endif
/* Native-provider bridge, requested as GetApiFunction(3). Unlike the copied
 * gameplay API, this opt-in table exposes callback-scoped engine addresses.
 * Do not cache a borrowed address. A native visitor may acquire its own
 * qualified reference or create a constraint while the visit is active.
 * Neither action guarantees continued world membership. Retire dependent
 * work on endpoint invalidation, reset or loss of event continuity. The
 * visitor executes on PLANCK's observed actor-maintenance thread with graph
 * then world write ownership, outside the API registry mutex. Only compatible
 * Havok native adapters should consume this table. */
typedef struct PlanckNativeEndpoint {
    uint32_t size, phase;
    PlanckEndpoint endpoint;
    uint64_t rigidBody, world; /* borrowed hkpRigidBody*, hkpWorld*, Windows x64 */
    PlanckVec3 worldPosition; float worldRotation[4];
    uint64_t sample, geometryRevision;
} PlanckNativeEndpoint;

typedef PlanckStatus (PLANCK_CALL *PlanckEndpointVisitor)(const PlanckNativeEndpoint*,void*);

typedef struct PlanckPhysicalInteropAPI {
    uint32_t size, version;
    PlanckStatus (PLANCK_CALL *WithAttachmentEndpoint)(PlanckToken client,PlanckToken lease,
        PlanckEndpointVisitor visitor,void* context);
} PlanckPhysicalInteropAPI;

/* A client that keeps an attachment across frames needs lifecycle events,
 * lease control and the native visit. No actor-copy tail is required.
 * Availability of the live world/thread is checked on every visit. */
static inline int PlanckSupportsAttachmentVisits(const PlanckSynergyAPI* api,
                                                  const PlanckPhysicalInteropAPI* bridge) {
    return api && api->size >= offsetof(PlanckSynergyAPI, ReleaseLease) + sizeof(api->ReleaseLease) &&
        api->version == 2 && (api->capabilities & PLANCK_CAP_ENDPOINTS) &&
        api->RegisterClient && api->ReleaseClient && api->Subscribe && api->Unsubscribe &&
        api->AcquireAttachmentEndpoint && api->ReleaseLease &&
        bridge && bridge->size >= offsetof(PlanckPhysicalInteropAPI, WithAttachmentEndpoint) +
            sizeof(bridge->WithAttachmentEndpoint) && bridge->version == 1 && bridge->WithAttachmentEndpoint;
}
#ifdef __cplusplus
}
#endif
#pragma pack(pop)
#endif
