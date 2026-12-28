# PLANCK additive cooperation API revision 2

Loading the module and negotiating tables must not depend on constructing
a Skyrim string before the runtime check. The original 001 hit record
contains a `BSFixedString`. Its private storage now starts empty. A gameplay
hit prepares the complete record before publishing it and releases the prior
node after unlocking. The 001 getter still returns a value, including the
original empty value before the first hit. Only call game methods in their
documented game phases. Loading the DLL alone exercises neither hit handling
nor SKSE initialization.

The 001 getter reports the most recently published hit. A nested attack can
change that value during dispatch. To inspect the current synchronous hit,
read the event's own `extendedHitData`. The first population matching the
attacker, target and logical hand owns the supplemental record and the
fatal impulse decision. Nested attacks have independent records, even with
no synergy clients. `GetCurrentHitEvent()` is valid on the dispatching
thread only. An ordinary nested event hides its parent until it returns.
Do not retain the event pointer. Delayed or copied engine data outside
the matching scope still uses the legacy latest-hit fallback. For durable
correlation use the revision-2 snapshot ID and epoch.

The source implements the plain-C table in [planck_synergy.h](../include/planck_synergy.h).
At PostPostLoad or later, use the registered SKSE name `PLANCK` and the original message.
With the SKSE VR messaging interface and the caller's plugin handle in scope, discover the table as follows.

```cpp
PlanckApiRequest request{};
if (!messaging || !messaging->Dispatch(handle, PLANCK_SKSE_GET_INTERFACE, &request,
                                       sizeof(request), PLANCK_SKSE_RECIPIENT) || !request.getApi)
    return;
const auto* api = static_cast<const PlanckSynergyAPI*>(request.getApi(PLANCK_QUERY_SYNERGY));
if (!api || api->size < offsetof(PlanckSynergyAPI, CopyActorPhysics) + sizeof(api->CopyActorPhysics) ||
    api->version != 2 || !(api->capabilities & PLANCK_CAP_ACTORS) || !api->RegisterClient ||
    !api->ReleaseClient || !api->CopyActorPhysics)
    return;
```

The selectors `PLANCK_QUERY_*` choose services. Each table has its own version, size and required functions.
Check only the prefix you use. For example, the physical interop selector is 3 and its table version is 1.
The message accepts at least one function pointer and preserves any trailing bytes.
Revision 001, its vtable and its extended hit event remain unchanged. The cooperation API is under development.

## Ownership and callback lifetime

Register a unique UTF-8 client ID. Every endpoint, actor-policy lease, geometry request and callback registration belongs to that client. Another client cannot release or query its resources. Tokens are process-local, monotonic and never serialized. RegisterClient zeroes its output on failure. Resource limits return `LIMIT`: 64 clients, 512 resources, 512 published actors, 256 bodies per actor, 16 hit policy callbacks and 256 retained hit snapshots.

`Unsubscribe` removes both event subscriptions and hit policy registrations. `ReleaseClient` closes the client and stops new callbacks before testing drainage. Both are nonblocking: `BUSY` means a callback is in flight; retry after it returns. Only `OK` confirms it is safe to free callback code/context. A callback can remove itself, but gets `BUSY` until it has returned. A closing client cannot acquire new resources. There is no background waiter, blocking unload or implicit DLL pin. `ReleaseLease` releases endpoints, actor policies and retained geometry request records. Geometry changes already applied to a live body are persistent until another proposal or body replacement; releasing a completed request is not a shape rollback. A native replacement already admitted to Havok cannot be cancelled or discarded before adoption/lifetime invalidation; cancellation, release and client closure return `BUSY` during that interval.

All public entry points contain C++ implementation exceptions. Callbacks must not throw or block. A throwing observer is retired; a throwing, malformed or slow hit policy is retired and vetoes that hit. Copy operations and nonblocking resource removal are allowed from callbacks. Registration, endpoint acquisition and new actor-policy requests return `REENTRANT` there. No callback may change live engine objects, inventory, damage or ragdolls. The copied decision is the only writable hit-policy output. Consumer teardown must drain every provider that still calls its code.

## Samples, generations and phases

For discovery use `CopyActorPhysics`. For a recurring read of one chosen body,
save its entire `PlanckBodyRef`. The optional `CopyBodyPhysics` tail reads the
actor header and just that body under one registry lock. The actor's
`bodyCount` remains the size of the full publication. No engine object, new
lease or timestamp lookup is needed for a current 80-byte actor record.
The 72-byte record and the 128- and 136-byte table prefixes retain their layouts.

```c
/* api and client were obtained from PLANCK, selected came from discovery. */
PlanckActorPhysics actor = {0};
PlanckBodyPhysics body = {0};
actor.size = sizeof(actor);
body.size = sizeof(body);
if (PlanckSupportsCopyBodyPhysics(api)) {
    PlanckStatus status = api->CopyBodyPhysics(client, selected, &actor, &body);
    /* Use the outputs only on PLANCK_OK. PLANCK_STALE retires this binding. */
} else {
    /* Use CopyActorPhysics and compare every generation before accepting a body. */
}
```

For a build supporting older headers, guard the optional call with
`#ifdef PLANCK_CAP_COPY_BODY_PHYSICS`. At runtime the helper checks the
table size, revision, capability and function pointer. A failed read leaves
both outputs unchanged. Never retry a stale read by handle and index alone.
The independent named `CopyBodyPose` query reads an actor by bone name in an
SKSE task. It remains available without a registered client or a published body list.

Set every input/output record's `size` to `sizeof(record)` and zero reserved fields. The ABI fixes packing to 8 and uses fixed-width integer fields, POD records and caller buffers; it transfers no STL values or allocated memory. Vector units are meters, axes are the game's Havok axes. Capsule endpoints and endpoint attachment points are body-local; position/xyzw rotation map body-local to Havok world space. There is no player hand remapping: hit hand is right=0, left=1, unavailable=2.

`CopyActorPhysics` atomically copies actor metadata and its complete body array. On `BUFFER`, only required capacity is returned; retry to obtain one coherent sample. All copied bodies share the returned sample ID. Samples are observations from the main actor maintenance pass, not a promise that a cached pose stays live. Native publication acquires graph then world ownership and commits the registry copy before releasing either lock; publication observers dispatch afterward. The stored numerical native identities are comparison keys, never dereferenced by an executor. Samples include main-frame count, the separate prephysics-tick count, and PLANCK's frame time in seconds. Active ragdolls only are published; absence is `NOT_FOUND`, not an assertion that an arbitrary NPC has no collision or no body.

For a new pose reader, `CopyActorPhysics` returns the pose, actor/body generations, and `observedAtNs` in one call. Check the returned actor record size before reading the tail. The timestamp uses QPC-based monotonic nanoseconds (MSVC steady clock) at body capture, so Body Slots can compare it to a HIGGS palm observation. Zero means the source clock is unavailable. The field `timeSeconds` retains PLANCK's elapsed frame clock. Clients built with the 72-byte actor record still receive exactly that prefix. They can use `CopyActorSampleTime` when the table size and `PLANCK_CAP_SAMPLE_TIME` bit support it, and retry a stale sample.

An endpoint contains an owned lease, actor handle, epoch, actor generation, body generation/index and copied local point. Acquire validates the exact publication; Validate checks ownership and current generations. Actor/model/ragdoll/body-list replacement, deactivation/unload, physical entity removal/deletion and world/load reset invalidate dependent endpoints and actor-policy leases. Invalidation callbacks name the old actor reference. Actor and body generation tokens never recycle within the process. A geometry revision is separate from body generation.

SKSE PreLoadGame suspends API publication, advances its epoch and cancels queued hit work; PostLoadGame (including failure) resumes publication. A successful load, NewGame or world replacement also resets physical tracking. Client identities and subscriptions survive reset. Global hit registrations survive; actor-scoped hit registrations retain their exact old reference and cannot attach to a replacement. Release retired resources explicitly. A reset cancels outstanding geometry request records and advances the epoch; it never resolves an old native address against a replacement body.

| Operation/callback | Thread and phase contract |
|---|---|
| Public table calls | Any thread; copied registry access is mutex protected |
| Actor, hit, drive, endpoint and reset event observations | SKSE main task. The event carries its original source phase and thread |
| Veto and numeric decisions | Synchronous on the native hit path. Clutter can already hold world ownership |
| Entity removal, world changes and load | Revoke affected references immediately on the originating thread, before the queued notification |

The native adapter schedules passive observers after the producer's lock scope ends. They receive copied records on the main task. The queue holds 1,024 events. An affected subscription receives `PLANCK_EVENT_GAP` when its deliveries overflow. Refresh live state after a gap or epoch change. New subscribers receive only subsequently emitted events. Unsubscribe before freeing callback context and retry `BUSY` until drainage completes. Hit event `subject` is its snapshot ID. Read it before eviction or reset. The separate native endpoint visitor borrows world-owned objects only for its call. HIGGS owns the constraint and revalidates endpoint rights before each native operation.

## Hit interpretation and commitment

`RequestActorPolicy` returns an immediate owned restriction lease for the exact actor generation. Suppress-hits is an OR across matching leases. Clutter damage scales use the smallest requested scale in [0,1]. Releasing one lease never restores or edits global PLANCK settings. These are commutative restrictions; registrations do not compete for an exclusive user action and do not use registration-time priority.

The native melee task checks actor-wide policies before the swing. A detached contact node clears anatomical attribution. The actor can still receive the hit or a policy veto. The task rechecks the epoch, actor generation and contact node before attaching evidence to `HitActor`. A queued hit from an earlier epoch follows the original engine handle lookup without consulting policies from the new epoch. Clutter evaluates its policies after populating HitData and before `Actor_GetHit`, cooldown and hitting-object damage. An effective veto suppresses those effects. Loss of a passive observer or its history preserves the native action. `HANDLER_INVOKED` confirms the native call returned. Health loss requires separate evidence.

Matching early policies each receive a copy of the same pending candidate, including any actor-wide clutter cap. One callback's decision cannot change the next callback's input. Vetoes compose by OR, clutter damage factors by minimum. Callbacks are visited in registration order. A throwing or malformed callback or a measured overrun of 1 ms disables that callback and vetoes the hit. If the 2 ms cooperative group budget prevents evaluating a remaining callback, the hit is vetoed. The group has at most 16 callbacks. Early melee supplies `proposedDamage=-1`. The optional numeric field policy below runs after native population supplies actual values. Clutter supplies proposed engine damage before commitment.

BeginHit snapshots remain pending until the actual native commitment or early-return cancellation calls FinishHit. A denied hit is already terminal. FinishHit publishes exactly one immutable allowed/cancelled result and cannot turn a denial into an allowed result. Actor generation invalidation removes outdated contact attribution and numeric edits. An explicit veto remains terminal. Otherwise the retained attempt stays pending until the native path reports whether its handler ran. A reset that already evicted the snapshot does not recreate an old-epoch record or emit a hit event referring to that evicted snapshot. `PLANCK_HIT_FINALIZED` (also named `PLANCK_HIT_COMMITTED` for earlier consumers) reports the final processing outcome. Check the snapshot: allowed means the native hit handler ran, denied means a policy veto, and cancelled means the hit did not reach the handler. Health loss is not measured. This API covers PLANCK player melee and PLANCK clutter physics damage, not every ordinary engine/spell/projectile hit.

When all 256 retained hits are pending, the next hit still runs matching policies. Its policy callback receives a snapshot with `hitId=0`, valid only during that call. No candidate or final event is issued for that unrecorded hit. Reading hit history can never veto a hit.

## PPB capsule geometry adoption

### Observing contacts and fitting the right capsule

Request 6 returns the [body contact interface](../include/planck_contacts.h). Subscribe to a particular actor/body generation with `WatchBody` and poll `CopyLatest` outside physics. `ReleaseLease` removes the watch. The source is an enabled potential contact as reported to PLANCK's Havok listener, before PLANCK applies its filters. The copy includes a world position, oriented normal, both point velocities in m/s, main frame, physics tick and monotonic observation time. A sequence gap counts skipped intermediate observations. An absent observation leaves solver response and damage unknown.

The version-1 table has an additive `CopyContact` tail at byte offset 32 (Windows x64). Check `size >= offsetof(PlanckContactsAPI, CopyContact) + sizeof(api->CopyContact)` before accessing it. Earlier members keep their offsets and behavior. Each live watch retains its latest 64 observations without allocating in the physics listener. Given hit evidence's `(epoch, contactId)`, `CopyContact` returns that exact geometric witness from the owned watch of either contact end, even after `CopyLatest` has advanced. A watch only sees contacts observed after its registration. `NOT_FOUND` means the ID was unobserved by that watch or evicted; `STALE` means an old epoch or invalidated body/watch. Release, client closure, reset and body replacement discard history. Failed copies leave the caller's output unchanged. Consumers must treat unavailable history as missing evidence; they must never substitute a nearby or latest contact. Retention and lookup cannot veto a hit.

A direct capsule can supply its geometry revision. A flat list of capsules can also supply its enabled child index when current shape identity, capsule data and filters match the published revision. An unsupported or changed root yields revision zero and an unknown child key. Both ends get the same PLANCK contact ID when both are watched. The other actor/body reference requires an independent watch on that end. Use `ResolvePoseBody` on an SKSE main task to turn a successful named pose generation into a full body reference. It checks the freshly locked model, ragdoll, world and physical body. A name collision returns `CONFLICT`; a removed or replaced body returns `STALE`. PPB maps these physical identities using its own published geometry. Provider-local integer values are never interchangeable.

### Following a hit and selecting a damage rule

Request 7 returns the [hit evidence and numeric rule interface](../include/planck_hit_application.h). A hit may carry the originating PLANCK contact ID within the same epoch. Only paths that carry the ID directly from the listener through the native hit receive it. Zero indicates missing evidence. `ADMITTED` means that veto processing passed. `POPULATED_MELEE` means the engine populated the matching native melee record. `HANDLER_INVOKED` is recorded after the native hit call returns. Consumers querying final health loss or solver impulse must treat them as unavailable.

A numeric rule receives the copied populated melee hit and can pass or choose a finite factor from zero to one. Users order competing rules in the PLANCK INI section `[MeleeDamagePolicies]`, using the stable lowercase rule ID as the key and an integer rank as the value. Higher rank runs first. Equal ranks use lexical rule ID order. An unavailable, malformed or over-budget choice yields the next eligible rule. The winning factor is bounded by the minimum of the target's explicitly requested `PLANCK_POLICY_CAP_MELEE_FACTOR` leases. `FACTOR_SELECTED` records an accepted factor, including one. `SCALE_APPLIED` always means that exactly these seven populated native `HitData` fields were multiplied once by `appliedFactor` before the melee handler: `totalDamage`, `healthDamage`, `physicalDamage`, `targetedLimbDamage`, `resistedPhysicalDamage`, `resistedTypedDamage` and `reflectedDamage`. It covers no other field and does not certify handler invocation or health loss. Selecting factor one performs no write and omits `SCALE_APPLIED`. Terminal, critical, limb, bash, prediction and unsupported outcomes keep their original values. These rules cannot amplify damage or rewrite game decisions. Removing the registration and its callback context uses the revision-2 drainage protocol.

### Applying geometry changes

`PLANCK_CAP_CAPSULE_GEOMETRY` is advertised when the native geometry adapter is installed at plugin startup. `RequestActorGeometry` validates the exact world/actor/body generations and expected geometry revision, finite body-local capsule endpoints bounded to +/-100 meters per component, and radius in (0,10] meters. Only a direct capsule with an independent engine-clonable wrapper is supported. Compound and noncapsule shapes return `UNSUPPORTED`; the API does not reinterpret them as capsules. A competing pending proposal for the same body returns `CONFLICT`. Its owner can query the copied accepted/completed/rejected/cancelled result and release the retained request with `ReleaseLease`.

Queued requests contain copied identities and geometry, never an engine pointer. The existing actor-maintenance pass acquires graph then world write ownership, captures current live ragdoll bodies and publishes that sample before processing proposals against that exact capture. A separate native gate serializes physical admission against reset and lifetime invalidation; no registry mutex is held while the engine applies geometry. The native adapter uses the existing engine `NiObject_Clone` binding to clone the shape wrapper. It verifies that both wrapper and native capsule are independent, edits the clone, and asks the rigid body's shape setter to refresh its broadphase/agent cache. Authored/shared capsules are never changed. Mass and inertia are preserved; this fitting operation is not a mass-policy service.

A critical-operation lock postpones admission. If Havok itself defers a replacement, the request remains accepted and cannot be cancelled, released or dropped by client closure until actual adoption or body invalidation. Completion requires observing that the exact cloned capsule is installed; it does not mean only that a setter was called. Geometry revision advances once. Shape/result observers dispatch after graph/world locks are released. The private adapter retains each installed wrapper and native body (at most 512 live shape records) until that entity is removed. Removal clears the wrapper back-pointer before retiring the wrapper, so a separately retained native body cannot refer to freed wrapper memory. Reset cancels API work but does not prematurely drop wrappers still referenced by live or deferred native bodies; engine entity removal performs their final retirement.

## Native endpoint bridge for HIGGS

Request `GetApiFunction(3)` to obtain the version-1 [PlanckPhysicalInteropAPI](../include/planck_physical_interop.h). This is a deliberately separate native-provider interface; the revision-2 gameplay table still transfers only copied data. An executor registers its own PLANCK client and independently acquires an endpoint from the copied body reference/local point supplied by its gameplay provider. Another client's lease is never silently adopted.

`WithAttachmentEndpoint` is synchronous. It is available only on the thread observed by PLANCK's actor-maintenance pass; before that pass or from another thread it returns `BUSY`. The caller must invoke it at a main maintenance boundary before acquiring any engine/world lock. The native resolver retains the actor and world, acquires graph then world write ownership, freshly resolves the same live body index, and rechecks actor/model/body/lineage generations before invoking the visitor. A stale endpoint never exposes a native pointer. The callback receives `PlanckNativeEndpoint`: borrowed `hkpRigidBody*` and `hkpWorld*` encoded as 64-bit addresses, copied pose, exact endpoint and observed sample/geometry revision. It runs outside the API registry mutex while the native lifetime gate and graph/world ownership remain held.

This privileged callback is for compatible HIGGS/Havok adapters. Engine addresses are valid only until it returns: no caching, freeing, serialization or later dereference. HIGGS may create its own constraint or acquire its own qualified native reference in that visit, and must retire dependent work when `ENDPOINT_INVALIDATED` or reset arrives. A retained reference keeps memory alive, not membership in a world. No inventory/gameplay calls, waiting, further graph/world acquisitions or recursive bridge calls are permitted. The visitor must not throw. Endpoint/client removal returns `BUSY` until a currently admitted visitor returns; only successful drainage permits unloading its code/context.

Use `PlanckSupportsAttachmentVisits` with the two returned tables before registering a
persistent attachment client. This checks the service prefixes, including event and
lease operations. It cannot predict the current world or thread. Stop applying an
attachment on invalidation or reset. A deferred event gap can hide an invalidation,
so reacquire evidence before further use. If lease removal reports `PLANCK_BUSY`,
keep its token and retry after the current visitor returns.

The visitor compares a fresh capture under the world lock with the published
body. A changed world, shape address, capsule dimensions or list contents
returns `PLANCK_STALE` before the callback. A moving body can still be visited.
Its position and rotation come from the visit, while the sample and geometry
revision identify the publication against which the visit was checked.
After a successful capsule replacement PLANCK reads back the installed shape,
checks the requested geometry and publishes its observed identity. A setter
return alone cannot advance the revision.

## Verification and remaining work

The separate [compound-capsule geometry API](compound-geometry-api.md), discovered with `GetApiFunction(5)`, adds coherent child snapshots and atomic existing-list fitting requests. It complements direct capsule adoption without changing the revision-2 table. It supports bounded capsule-only lists with independently cloned wrappers; arbitrary new topology or a mixed-shape editor is not advertised.

The separate [version-1 scoped drive policy](drive-api.md), discovered with `GetApiFunction(4)`, adds actor-generation pivot restrictions, three selected controller gains, body-specific weight multipliers and copied drive observations. It preserves the tables above and keeps PLANCK as the actual native writer. Full PPB pose-conforming and arbitrary joint/controller edits remain outside that bounded contract.

The [self-contained contract tests](../test/README.md) compile the current registry and public C headers directly. Separate fixtures compile extracted current native adapter functions against explicit engine doubles; supplemental source assertions check selected wiring. The runner records those coverage levels separately and includes negative controls for exact contact history and the seven-field damage receipt. No game or proprietary SDK is required. These tests do not establish native plugin initialization, real Havok behavior or gameplay acceptance.

Actor sampling and drive observation start with the first registered client. Releasing the last client drops its copies and stops sampling. A melee task queued before registration uses its original path. [Interaction framework proposal](https://github.com/Vhodnoylogin/body-pouches/blob/main/docs/trinity-synergy/concept-en.md).
