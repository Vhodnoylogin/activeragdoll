#include "synergy_runtime.h"
#include <atomic>
#include <cassert>
#include "support/check.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <thread>
#include <type_traits>
#include <vector>
extern "C" int run_c_consumer(const PlanckSynergyAPI*);
using namespace PlanckSynergy;
const auto* api=GetAPI();
static_assert(std::is_standard_layout_v<PlanckHitSnapshot> && std::is_trivially_copyable_v<PlanckBodyPhysics>);
PlanckToken Client(const char* name){PlanckClientIdentity i{sizeof(i),0,{}};assert(strlen(name)<sizeof(i.id));std::memcpy(i.id,name,strlen(name)+1);PlanckToken c=0;assert(api->RegisterClient(&i,&c)==PLANCK_OK);return c;}
std::vector<BodySample> Bodies(uintptr_t first=100){
    std::vector<BodySample> b(2);
    for (size_t i = 0; i < b.size(); ++i) {
        auto& row = b[i];
        row.identity = first + i;
        row.lineage = 777;
        row.world = 888;
        row.rootShape = 1200 + i;
        row.state.size = sizeof(PlanckBodyPhysics);
        row.state.capsule = 1;
        row.state.capsuleRadius = .1f;
        row.state.capsuleB.z = .5f;
        row.state.worldRotation[3] = 1;
    }
    return b;
}
void Publish(uintptr_t first=100){PublishActor(42,999,false,10,20,1.,Bodies(first));}
PlanckBodyPhysics Copy(PlanckToken c){PlanckActorPhysics a{sizeof(a)};PlanckBodyPhysics b[2]{};b[0].size=b[1].size=sizeof(b[0]);uint32_t count=0;assert(api->CopyActorPhysics(c,42,&a,b,2,&count)==PLANCK_OK);assert(count==2&&a.sample==b[0].sample&&a.sample==b[1].sample);return b[0];}
struct Events {PlanckToken client=0,sub=0;unsigned count=0;PlanckStatus removal=999;bool selfRemove=false,closeClient=false;};
void PLANCK_CALL Event(const PlanckEvent* e,void* p){auto& x=*static_cast<Events*>(p);++x.count;assert(e->size==sizeof(*e));if(x.selfRemove)x.removal=api->Unsubscribe(x.client,x.sub);if(x.closeClient)x.removal=api->ReleaseClient(x.client);}
void PLANCK_CALL Deny(const PlanckHitSnapshot* h,PlanckHitDecision* d,void* p){assert(h->outcome==PLANCK_HIT_PENDING);++*static_cast<unsigned*>(p);d->deny=1;}
void PLANCK_CALL Reduce(const PlanckHitSnapshot*,PlanckHitDecision* d,void*){d->damageScale=.25f;}
void PLANCK_CALL RequireOriginalScale(const PlanckHitSnapshot* h,PlanckHitDecision* d,void* p){
    ++*static_cast<unsigned*>(p);
    d->deny=h->damageScale!=1.f;
}
void PLANCK_CALL ResetPolicy(const PlanckHitSnapshot*,PlanckHitDecision*,void*){Reset();}
void PLANCK_CALL Malformed(const PlanckHitSnapshot*,PlanckHitDecision* d,void*){d->damageScale=NAN;}
PlanckGeometryRequest Geometry(PlanckBodyPhysics b){return {sizeof(PlanckGeometryRequest),0,b.body,b.geometryRevision,{0,0,0},{0,0,.6f},.12f,0};}
PlanckHitSnapshot Hit(uint32_t kind=PLANCK_HIT_CLUTTER){return BeginHit(kind,42,1,{},{},10.f,2,10,20);}
void Lifecycle(){
    Reset();assert(!HasClients());assert(CaptureHitEpoch()==0);
    auto a=Client("lifecycle.a"),b=Client("lifecycle.b");Publish();assert(run_c_consumer(api)==1);auto body=Copy(a);
    PlanckEndpointQuery q{sizeof(q),0,body.body,{0,0,.2f},0};PlanckEndpoint e{sizeof(e)};
    assert(api->AcquireAttachmentEndpoint(a,&q,&e)==PLANCK_OK);
    assert(api->ReleaseLease(b,e.lease)==PLANCK_INVALID);
    Events events{a};assert(api->Subscribe(a,PLANCK_ENDPOINT_INVALIDATED,Event,&events,&events.sub)==PLANCK_OK);
    Publish();assert(api->ValidateAttachmentEndpoint(a,e.lease,&e)==PLANCK_OK);
    Publish(200);assert(events.count==1&&api->ValidateAttachmentEndpoint(a,e.lease,&e)==PLANCK_STALE);
    auto replacement=Copy(a);assert(replacement.body.actor.actorGeneration!=body.body.actor.actorGeneration);
    assert(api->AcquireAttachmentEndpoint(a,&q,&e)==PLANCK_STALE);
    q.body=replacement.body;assert(api->AcquireAttachmentEndpoint(a,&q,&e)==PLANCK_OK);
    InvalidateBody(200);assert(events.count==2&&api->ValidateAttachmentEndpoint(a,e.lease,&e)==PLANCK_STALE);
    Publish();body=Copy(a);Reset();Publish();assert(Copy(a).body.actor.epoch!=body.body.actor.epoch);
    assert(api->ReleaseClient(a)==PLANCK_OK);assert(api->ReleaseClient(b)==PLANCK_OK);
}
void CoherentSnapshotsAndLoading(){
    Reset();auto c=Client("snapshots");Publish();std::atomic<bool> done=false;
    std::atomic<bool> readerReady=false;
    std::atomic<unsigned> phase=0,observed=0;
    std::thread publisher([&]{
        while(!readerReady.load())std::this_thread::yield();
        for(unsigned round=1;round<=64;++round){
            for(unsigned i=0;i<16;++i){
                auto bodies=Bodies();for(auto& b:bodies)b.state.worldPosition.x=static_cast<float>(round*16+i);
                PublishActor(42,999,false,round*16+i,20,1.,bodies);
            }
            phase.store(round);
            // Require an actual coherent read before this phase can finish.
            while(observed.load()<round)std::this_thread::yield();
        }
        done.store(true);
    });
    unsigned reads=0;readerReady.store(true);
    while(!done.load()){
        const auto round=phase.load();
        PlanckActorPhysics actor{sizeof(actor)};PlanckBodyPhysics bodies[2]{};bodies[0].size=bodies[1].size=sizeof(bodies[0]);uint32_t required=0;
        assert(api->CopyActorPhysics(c,42,&actor,bodies,2,&required)==PLANCK_OK);
        assert(bodies[0].sample==actor.sample&&bodies[1].sample==actor.sample&&bodies[0].worldPosition.x==bodies[1].worldPosition.x);
        PlanckActorPhysics latest{sizeof(latest)};
        PlanckBodyPhysics selected{sizeof(selected)};
        assert(api->CopyBodyPhysics(c, bodies[1].body, &latest, &selected) == PLANCK_OK);
        assert(selected.sample == latest.sample && selected.sample >= actor.sample);
        assert(selected.body.index == 1 && selected.body.bodyGeneration == bodies[1].body.bodyGeneration);
        if (latest.mainFrame >= 16)
            assert(selected.worldPosition.x == static_cast<float>(latest.mainFrame));
        ++reads;observed.store(round);
    }
    publisher.join();assert(reads>=64&&observed.load()==64);
    auto before=Copy(c);SetSuspended(true);Publish();PlanckActorPhysics actor{sizeof(actor)};uint32_t required=0;
    assert(api->CopyActorPhysics(c,42,&actor,nullptr,0,&required)==PLANCK_STALE);
    assert(Hit().outcome==PLANCK_HIT_CANCELLED);SetSuspended(false);Publish();assert(Copy(c).body.actor.epoch!=before.body.actor.epoch);
    assert(api->ReleaseClient(c)==PLANCK_OK);
}
void HitPolicies(){
    Reset();auto c=Client("hits");Publish();auto body=Copy(c);PlanckToken lease=0;
    PlanckActorPolicy scoped{sizeof(scoped),PLANCK_POLICY_SUPPRESS_HITS,body.body.actor,1.f,3};
    assert(api->RequestActorPolicy(c,&scoped,&lease)==PLANCK_OK);auto h=Hit();assert(h.outcome==PLANCK_HIT_DENIED);
    auto unrelated=BeginHit(PLANCK_HIT_CLUTTER,43,1,{},{},10.f,2,10,20);assert(unrelated.outcome==PLANCK_HIT_PENDING);FinishHit(unrelated.hitId,true);
    assert(api->ReleaseLease(c,lease)==PLANCK_OK);
    PlanckHitPolicy policy{sizeof(policy),3,{}};unsigned called=0;PlanckToken denial=0,reduction=0;
    assert(api->RegisterHitPolicy(c,&policy,Deny,&called,&denial)==PLANCK_OK);
    assert(api->RegisterHitPolicy(c,&policy,Reduce,nullptr,&reduction)==PLANCK_OK);
    h=Hit();assert(called==1&&h.outcome==PLANCK_HIT_DENIED&&h.damageScale==.25f);
    FinishHit(h.hitId,true);PlanckHitSnapshot result{sizeof(result)};assert(api->CopyHitSnapshot(c,h.hitId,&result)==PLANCK_OK&&result.outcome==PLANCK_HIT_DENIED);
    assert(api->Unsubscribe(c,denial)==PLANCK_OK);h=Hit();assert(h.outcome==PLANCK_HIT_PENDING&&h.damageScale==.25f);FinishHit(h.hitId,true);FinishHit(h.hitId,false);
    assert(api->CopyHitSnapshot(c,h.hitId,&result)==PLANCK_OK&&result.outcome==PLANCK_HIT_ALLOWED);
    h=Hit(PLANCK_HIT_MELEE);assert(h.damageScale==1.f);FinishHit(h.hitId,false);
    assert(api->Unsubscribe(c,reduction)==PLANCK_OK);
    PlanckToken malformed=0;assert(api->RegisterHitPolicy(c,&policy,Malformed,nullptr,&malformed)==PLANCK_OK);assert(Hit().outcome==PLANCK_HIT_DENIED);assert(Hit().outcome==PLANCK_HIT_PENDING); // bad policy retired
    PlanckToken reset=0;assert(api->RegisterHitPolicy(c,&policy,ResetPolicy,nullptr,&reset)==PLANCK_OK);assert(Hit().outcome==PLANCK_HIT_CANCELLED);
    assert(api->ReleaseClient(c)==PLANCK_OK);
}
void HitPolicyCandidate(){
    Reset();const auto client=Client("hits.original");Publish();
    PlanckHitPolicy policy{sizeof(policy),PLANCK_HIT_CLUTTER,{}};
    for(const bool reducerFirst:{true,false}){
        unsigned observed=0;
        PlanckToken first=0,last=0;
        assert(api->RegisterHitPolicy(client,&policy,reducerFirst?Reduce:RequireOriginalScale,&observed,&first)==PLANCK_OK);
        assert(api->RegisterHitPolicy(client,&policy,reducerFirst?RequireOriginalScale:Reduce,&observed,&last)==PLANCK_OK);
        const auto hit=Hit();
        assert(observed==1&&hit.outcome==PLANCK_HIT_PENDING&&hit.damageScale==.25f);
        FinishHit(hit.hitId,true);
        assert(api->Unsubscribe(client,first)==PLANCK_OK);
        assert(api->Unsubscribe(client,last)==PLANCK_OK);
    }
    assert(api->ReleaseClient(client)==PLANCK_OK);
}
void Drainage(){
    Reset();auto c=Client("drain.self");Publish();Events e{c};e.selfRemove=true;
    assert(api->Subscribe(c,PLANCK_ACTOR_CHANGED,Event,&e,&e.sub)==PLANCK_OK);
    InvalidateActor(42);assert(e.count==1&&e.removal==PLANCK_BUSY);Publish();assert(e.count==1);assert(api->Unsubscribe(c,e.sub)==PLANCK_OK);assert(api->ReleaseClient(c)==PLANCK_OK);
    c=Client("drain.client");Events closed{c};closed.closeClient=true;
    assert(api->Subscribe(c,PLANCK_RESET,Event,&closed,&closed.sub)==PLANCK_OK);Reset();assert(closed.count==1&&closed.removal==PLANCK_BUSY);Reset();assert(closed.count==1);assert(api->ReleaseClient(c)==PLANCK_OK);
    c=Client("drain.concurrent");std::atomic<bool> entered=false,leave=false;PlanckToken sub=0;
    struct Context {std::atomic<bool>* entered;std::atomic<bool>* leave;} context{&entered,&leave};
    auto callback=+[](const PlanckEvent*,void* p){auto& x=*static_cast<Context*>(p);x.entered->store(true);while(!x.leave->load())std::this_thread::yield();};
    assert(api->Subscribe(c,PLANCK_RESET,callback,&context,&sub)==PLANCK_OK);
    std::thread emitter([]{Reset();});while(!entered.load())std::this_thread::yield();
    assert(api->Unsubscribe(c,sub)==PLANCK_BUSY);leave.store(true);emitter.join();assert(api->Unsubscribe(c,sub)==PLANCK_OK);assert(api->ReleaseClient(c)==PLANCK_OK);
}
void GeometryRequests(){
    Reset();SetGeometryExecutorAvailable(false);auto c=Client("geometry");Publish();auto q=Geometry(Copy(c));PlanckToken request=999;
    assert(!(api->capabilities&PLANCK_CAP_CAPSULE_GEOMETRY));
    assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_UNSUPPORTED&&request==0);
    SetGeometryExecutorAvailable(true);assert(api->capabilities&PLANCK_CAP_CAPSULE_GEOMETRY);
    auto degenerate=q;degenerate.capsuleB=degenerate.capsuleA;
    assert(api->RequestActorGeometry(c,&degenerate,&request)==PLANCK_INVALID&&request==0);
    assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_OK&&request);
    PlanckToken other=0;assert(api->RequestActorGeometry(c,&q,&other)==PLANCK_CONFLICT);
    PlanckRequestResult result{sizeof(result)};
    assert(api->GetRequestResult(c,request,&result)==PLANCK_OK&&result.stage==PLANCK_REQUEST_ACCEPTED);
    unsigned called=0;
    auto execute=+[](PlanckToken id,const BodySample& body,const PlanckGeometryRequest& p,const std::vector<PlanckCapsuleEdit>&,void* x,BodySample& applied){
        assert(id);
        applied=body;
        applied.rootShape=6789;
        applied.state.capsuleA=p.capsuleA;
        applied.state.capsuleB=p.capsuleB;
        applied.state.capsuleRadius=p.radius;
        assert(body.identity==100&&p.radius==.12f);++*static_cast<unsigned*>(x);return PlanckStatus(PLANCK_OK);
    };
    DeferredEvents deferred;ProcessActorGeometry(42,999,Bodies(),execute,&called,&deferred);
    assert(called==1&&Copy(c).capsuleRadius==.12f&&Copy(c).geometryRevision==2);
    assert(api->GetRequestResult(c,request,&result)==PLANCK_OK&&result.stage==PLANCK_REQUEST_COMPLETED&&result.geometryRevision==2);
    assert(api->CancelRequest(c,request)==PLANCK_OK);assert(api->ReleaseLease(c,request)==PLANCK_OK);
    assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_STALE);
    q=Geometry(Copy(c));assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_OK);
    assert(api->CancelRequest(c,request)==PLANCK_OK);
    ProcessActorGeometry(42,999,Bodies(),execute,&called,&deferred);assert(called==1);
    assert(api->GetRequestResult(c,request,&result)==PLANCK_OK&&result.stage==PLANCK_REQUEST_CANCELLED);
    assert(api->ReleaseLease(c,request)==PLANCK_OK);
    assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_OK);InvalidateBody(100);Publish(200);
    assert(api->GetRequestResult(c,request,&result)==PLANCK_OK&&result.stage==PLANCK_REQUEST_CANCELLED);
    ProcessActorGeometry(42,999,Bodies(200),execute,&called,&deferred);assert(called==1);
    assert(api->ReleaseLease(c,request)==PLANCK_OK);
    q=Geometry(Copy(c));assert(api->RequestActorGeometry(c,&q,&request)==PLANCK_OK);
    auto pending=+[](PlanckToken,const BodySample&,const PlanckGeometryRequest&,const std::vector<PlanckCapsuleEdit>&,void*,BodySample&){return NativeGeometryPending;};
    ProcessActorGeometry(42,999,Bodies(200),pending,nullptr,&deferred);
    assert(api->CancelRequest(c,request)==PLANCK_BUSY&&api->ReleaseLease(c,request)==PLANCK_BUSY);
    assert(api->ReleaseClient(c)==PLANCK_BUSY); // Closing cannot drop an admitted native request.
    const auto competing=Client("geometry.competing");PlanckToken competingRequest=999;
    assert(api->RequestActorGeometry(competing,&q,&competingRequest)==PLANCK_CONFLICT&&competingRequest==0);
    assert(api->ReleaseClient(competing)==PLANCK_OK);
    Reset();assert(api->ReleaseClient(c)==PLANCK_OK);
    SetGeometryExecutorAvailable(false);
}
void VerifyGeometryAdoption() {
    Reset();
    SetGeometryExecutorAvailable(true);
    const auto client = Client("geometry.confirmation");
    Publish();
    const auto original = Copy(client);
    auto request = Geometry(original);
    unsigned calls = 0;
    // Simulate an executor that returns OK after a setter without observing the requested capsule.
    auto unchanged = +[](PlanckToken, const BodySample& source, const PlanckGeometryRequest&,
                         const std::vector<PlanckCapsuleEdit>&, void* context, BodySample& applied) {
        ++*static_cast<unsigned*>(context);
        applied = source;
        return PlanckStatus(PLANCK_OK);
    };
    for (const bool moved : {true, false}) {
        PlanckToken token{};
        assert(api->RequestActorGeometry(client, &request, &token) == PLANCK_OK);
        auto live = Bodies();
        if (moved) ++live.front().world;
        DeferredEvents events;
        ProcessActorGeometry(42, 999, live, unchanged, &calls, &events);
        assert(calls == (moved ? 0u : 1u));
        PlanckRequestResult result{sizeof(result)};
        assert(api->GetRequestResult(client, token, &result) == PLANCK_OK);
        assert(result.stage == PLANCK_REQUEST_REJECTED && result.status == PLANCK_STALE);
        assert(events.size() == 1 && events.front().type == PLANCK_REQUEST_RESULT);
        const auto now = Copy(client);
        assert(now.geometryRevision == original.geometryRevision && now.sample == original.sample);
        assert(now.capsuleRadius == original.capsuleRadius);
        assert(api->ReleaseLease(client, token) == PLANCK_OK);
        // Drain the pending check and prove that a later request rearms it.
        ProcessActorGeometry(42, 999, live, unchanged, &calls, &events);
        assert(events.size() == 1);
    }
    assert(api->ReleaseClient(client) == PLANCK_OK);
    SetGeometryExecutorAvailable(false);
}
PlanckStatus ResolveTest(PlanckToken c,PlanckToken lease,const PlanckEndpoint& e,PlanckEndpointVisitor visitor,void* context){
    PlanckNativeEndpoint n{};n.size=sizeof(n);n.rigidBody=100;n.world=888;n.endpoint=e;n.worldRotation[3]=1;
    return VisitResolvedEndpoint(c,lease,999,Bodies().front(),n,visitor,context);
}
void PhysicalBridge(){
    Reset();auto c=Client("native.bridge");Publish();auto body=Copy(c);PlanckEndpoint e{sizeof(e)};
    PlanckEndpointQuery q{sizeof(q),0,body.body,{0,0,.2f},0};
    assert(api->AcquireAttachmentEndpoint(c,&q,&e)==PLANCK_OK);
    const auto* bridge=GetPhysicalInteropAPI();assert(bridge->version==1&&bridge->size==16);
    assert(PlanckSupportsAttachmentVisits(api,bridge));
    auto legacy=*api;
    legacy.size=offsetof(PlanckSynergyAPI,ReleaseLease)+sizeof(legacy.ReleaseLease);
    legacy.CopyActorPhysics=nullptr;
    legacy.capabilities=PLANCK_CAP_ENDPOINTS;
    assert(PlanckSupportsAttachmentVisits(&legacy,bridge));
    --legacy.size;
    assert(!PlanckSupportsAttachmentVisits(&legacy,bridge));
    legacy=*api;legacy.ReleaseLease=nullptr;
    assert(!PlanckSupportsAttachmentVisits(&legacy,bridge));
    legacy=*api;legacy.capabilities&=~PLANCK_CAP_ENDPOINTS;
    assert(!PlanckSupportsAttachmentVisits(&legacy,bridge));
    auto truncated=*bridge;--truncated.size;
    assert(!PlanckSupportsAttachmentVisits(api,&truncated));
    truncated=*bridge;truncated.WithAttachmentEndpoint=nullptr;
    assert(!PlanckSupportsAttachmentVisits(api,&truncated));
    auto visit=+[](const PlanckNativeEndpoint* n,void* value)->PlanckStatus{
        assert(n->rigidBody==100&&n->world==888&&n->endpoint.localPoint.z==.2f&&n->sample);
        ++*static_cast<unsigned*>(value);return PLANCK_OK;
    };
    unsigned calls=0;InstallNativeEndpointResolver(nullptr);
    assert(bridge->WithAttachmentEndpoint(c,e.lease,visit,&calls)==PLANCK_UNSUPPORTED);
    InstallNativeEndpointResolver(ResolveTest);
    assert(bridge->WithAttachmentEndpoint(c,e.lease,visit,&calls)==PLANCK_OK&&calls==1);
    auto release=+[](const PlanckNativeEndpoint*,void* value)->PlanckStatus{
        auto* pair=static_cast<PlanckToken*>(value);assert(api->ReleaseLease(pair[0],pair[1])==PLANCK_BUSY);
        assert(api->ReleaseClient(pair[0])==PLANCK_BUSY);return PLANCK_OK;
    };
    PlanckToken pair[2]{c,e.lease};assert(bridge->WithAttachmentEndpoint(c,e.lease,release,pair)==PLANCK_OK);
    assert(api->ReleaseClient(c)==PLANCK_OK);
    c=Client("native.bridge.stale");
    assert(api->AcquireAttachmentEndpoint(c,&q,&e)==PLANCK_STALE);
    Publish();q.body=Copy(c).body;assert(api->AcquireAttachmentEndpoint(c,&q,&e)==PLANCK_OK);
    Publish(200);assert(bridge->WithAttachmentEndpoint(c,e.lease,visit,&calls)==PLANCK_STALE&&calls==1);
    assert(api->ReleaseClient(c)==PLANCK_OK);InstallNativeEndpointResolver(nullptr);
}
void PLANCK_CALL InvalidatePolicy(const PlanckHitSnapshot*,PlanckHitDecision* d,void* p){
    InvalidateActor(42);
    d->damageScale=.25f;
    d->deny=p!=nullptr;
}
void InvalidationDuringPolicy(){
    Reset();auto c=Client("hits.invalidate");Publish();PlanckHitPolicy p{sizeof(p),3,{}};PlanckToken policy=0;
    Events terminal{c};assert(api->Subscribe(c,PLANCK_HIT_COMMITTED,Event,&terminal,&terminal.sub)==PLANCK_OK);
    assert(api->RegisterHitPolicy(c,&p,InvalidatePolicy,nullptr,&policy)==PLANCK_OK);
    // Retained attempts remain pending until the native path reports its result,
    // including when an actor was replaced after initial policy evaluation.
    for(unsigned i=0;i<300;++i){
        Publish();
        const bool invoked=(i%2)==0;
        const auto h=BeginHit(invoked?PLANCK_HIT_CLUTTER:PLANCK_HIT_MELEE,42,1,{},{},10.f,2,10,20,
            {CaptureHitEpoch(),123});
        assert(h.hitId&&h.outcome==PLANCK_HIT_PENDING&&h.damageScale==1.f);
        assert(!PrepareHitForHandler(h,true));
        assert(terminal.count==i);
        FinishHit(h.hitId,invoked);
        FinishHit(h.hitId,!invoked);
        PlanckHitSnapshot copied{sizeof(copied)};
        PlanckHitEvidence evidence{sizeof(evidence)};
        assert(api->CopyHitSnapshot(c,h.hitId,&copied)==PLANCK_OK);
        const uint32_t expectedOutcome = invoked ? PLANCK_HIT_ALLOWED : PLANCK_HIT_CANCELLED;
        assert(copied.outcome == expectedOutcome);
        assert(GetHitApplicationAPI()->CopyEvidence(c,h.hitId,&evidence)==PLANCK_OK);
        assert(!evidence.contactId&&static_cast<bool>(evidence.facts&PLANCK_HANDLER_INVOKED)==invoked);
        assert(terminal.count==i+1);
    }
    assert(api->Unsubscribe(c,policy)==PLANCK_OK);
    assert(api->RegisterHitPolicy(c,&p,InvalidatePolicy,&terminal,&policy)==PLANCK_OK);
    Publish();const auto denied=Hit();
    assert(denied.outcome==PLANCK_HIT_DENIED&&terminal.count==301);
    FinishHit(denied.hitId,true);assert(terminal.count==301);
    assert(api->Unsubscribe(c,policy)==PLANCK_OK);

    // After policy evaluation, a separately replaced target also loses the
    // candidate's scale/attribution, but a real call still completes the hit.
    Publish();
    assert(api->RegisterHitPolicy(c,&p,Reduce,nullptr,&policy)==PLANCK_OK);
    const auto pending=BeginHit(PLANCK_HIT_CLUTTER,42,1,{},{},10.f,2,10,20,{CaptureHitEpoch(),123});
    assert(pending.damageScale==.25f);
    Publish(200);
    assert(!PrepareHitForHandler(pending,true));
    FinishHit(pending.hitId,true);
    PlanckHitSnapshot copied{sizeof(copied)};
    PlanckHitEvidence evidence{sizeof(evidence)};
    assert(api->CopyHitSnapshot(c,pending.hitId,&copied)==PLANCK_OK&&copied.outcome==PLANCK_HIT_ALLOWED&&copied.damageScale==1.f);
    assert(GetHitApplicationAPI()->CopyEvidence(c,pending.hitId,&evidence)==PLANCK_OK&&!evidence.contactId&&(evidence.facts&PLANCK_HANDLER_INVOKED));
    assert(api->Unsubscribe(c,policy)==PLANCK_OK);
    assert(api->RegisterHitPolicy(c,&p,ResetPolicy,nullptr,&policy)==PLANCK_OK);
    auto reset=Hit();assert(reset.hitId&&reset.outcome==PLANCK_HIT_CANCELLED);
    assert(api->CopyHitSnapshot(c,reset.hitId,&copied)==PLANCK_NOT_FOUND);
    // Reset eviction must not resurrect an old epoch or emit an unqueryable hit.
    assert(terminal.count==302);FinishHit(reset.hitId,true);assert(terminal.count==302);
    assert(api->ReleaseClient(c)==PLANCK_OK);
}

void SampleClock() {
    const PlanckToken owner = Client("sample.clock");
    constexpr uint64_t captured = 702000000000ULL;
    PublishActor(42, 999, false, 10, 20, 1., Bodies(), nullptr, captured);
    PlanckActorPhysics actor{sizeof(actor)};
    PlanckBodyPhysics bodies[2]{{sizeof(PlanckBodyPhysics)},{sizeof(PlanckBodyPhysics)}};
    uint32_t count = 0;
    assert(api->CopyActorPhysics(owner,42,&actor,bodies,2,&count)==PLANCK_OK);
    assert(actor.size==sizeof(actor) && actor.observedAtNs==captured && bodies[1].sample==actor.sample);
    actor.size=72; actor.observedAtNs=0x1234; // Old callers may have another object directly after the prefix.
    assert(api->CopyActorPhysics(owner,42,&actor,bodies,2,&count)==PLANCK_OK);
    assert(actor.size==72 && actor.observedAtNs==0x1234);
    const auto body = Copy(owner);
    uint64_t ns = 0;
    assert(api->capabilities & PLANCK_CAP_SAMPLE_TIME);
    assert(api->CopyActorSampleTime(owner, body.body.actor, body.sample, &ns) == PLANCK_OK && ns == captured);
    assert(api->CopyActorSampleTime(owner, body.body.actor, body.sample, &ns) == PLANCK_OK && ns == captured);
    PublishActor(42, 999, false, 10, 21, 1., Bodies(), nullptr, captured + 1000000);
    assert(api->CopyActorSampleTime(owner, body.body.actor, body.sample, &ns) == PLANCK_STALE && ns == 0);
    const auto next = Copy(owner);
    assert(api->CopyActorSampleTime(owner, next.body.actor, next.sample, &ns) == PLANCK_OK && ns == captured + 1000000);
    assert(api->CopyActorSampleTime(0, next.body.actor, next.sample, &ns) == PLANCK_INVALID && ns == 0);
    Reset();
    assert(api->CopyActorSampleTime(owner, next.body.actor, next.sample, &ns) == PLANCK_STALE && ns == 0);
    assert(api->ReleaseClient(owner) == PLANCK_OK);
}
void SelectedBodyPhysics() {
    Reset();
    const auto owner = Client("selected.body");
    PublishActor(42, 999, true, 48, 20, 0.5, Bodies(), nullptr, 918273);
    const auto ref = Copy(owner).body;
    PlanckActorPhysics actor{sizeof(actor)};
    PlanckBodyPhysics body{sizeof(body)};
    assert(api->CopyBodyPhysics(owner, ref, &actor, &body) == PLANCK_OK);
    assert(actor.observedAtNs == 918273 && actor.ragdolled && actor.bodyCount == 2);
    assert(actor.sample == body.sample && body.body.bodyGeneration == ref.bodyGeneration);
    actor.size = 72;
    actor.observedAtNs = 42;
    assert(api->CopyBodyPhysics(owner, ref, &actor, &body) == PLANCK_OK);
    assert(actor.size == 72 && actor.observedAtNs == 42);

    const auto reject = [&](PlanckToken client, PlanckBodyRef target, PlanckStatus reason) {
        const auto actorBefore = actor;
        const auto bodyBefore = body;
        assert(api->CopyBodyPhysics(client, target, &actor, &body) == reason);
        assert(std::memcmp(&actor, &actorBefore, sizeof(actor)) == 0);
        assert(std::memcmp(&body, &bodyBefore, sizeof(body)) == 0);
    };
    actor.size = 71;
    reject(owner, ref, PLANCK_INVALID);
    actor.size = sizeof(actor);
    --body.size;
    reject(owner, ref, PLANCK_INVALID);
    ++body.size;
    assert(api->CopyBodyPhysics(owner, ref, nullptr, &body) == PLANCK_INVALID);
    assert(api->CopyBodyPhysics(owner, ref, &actor, nullptr) == PLANCK_INVALID);
    reject(0, ref, PLANCK_INVALID);
    auto other = ref;
    other.actor.reserved = 1; reject(owner, other, PLANCK_INVALID);
    other = ref; other.reserved = 1; reject(owner, other, PLANCK_INVALID);
    other = ref; other.actor.handle = 0; reject(owner, other, PLANCK_INVALID);
    other = ref; ++other.actor.epoch; reject(owner, other, PLANCK_STALE);
    other = ref; ++other.actor.actorGeneration; reject(owner, other, PLANCK_STALE);
    other = ref; ++other.bodyGeneration; reject(owner, other, PLANCK_STALE);
    other = ref; ++other.index; reject(owner, other, PLANCK_STALE);
    other.index = UINT32_MAX; reject(owner, other, PLANCK_STALE);
    Publish(500);
    reject(owner, ref, PLANCK_STALE);
    const auto current = Copy(owner).body;
    SetSuspended(true);
    reject(owner, current, PLANCK_STALE);
    SetSuspended(false);
    Publish(500);
    reject(owner, current, PLANCK_STALE);
    const auto next = Copy(owner).body;
    assert(api->ReleaseClient(owner) == PLANCK_OK);
    reject(owner, next, PLANCK_INVALID);
}
void RefreshPublications() {
    Reset();
    const auto owner = Client("publication.refresh");
    auto live = Bodies();
    auto& part = live.front();
    part.state.capsule = 0;
    part.listIdentity = part.rootShape = 900;
    part.world = 18;
    DeferredEvents events;
    const auto publish = [&]() {
        events.clear();
        PublishActor(42, 999, false, 10, 20, 1., live, &events);
        return Copy(owner);
    };
    auto makeList = [&](uint32_t count) {
        part.children.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            auto& child = part.children[i];
            child.identity = 700 + i;
            child.state = {sizeof(PlanckShapeChild), i, PLANCK_SHAPE_CAPSULE, 1, i, 0,
                           {}, {0,0,.5f}, .1f, 0};
        }
    };
    makeList(1);
    auto first = publish();
    assert(events.size() == 1 && first.geometryRevision == 1);
    part.state.worldPosition.x = .75f;
    part.state.body = {};
    part.state.geometryRevision = 333;
    auto moved = publish();
    assert(events.empty() && moved.sample != first.sample && moved.worldPosition.x == .75f);
    assert(moved.body.bodyGeneration == first.body.bodyGeneration && moved.geometryRevision == 1);

    uint64_t revision = 1;
    const auto checkChildren = [&](uint32_t count) {
        const auto row = publish();
        ++revision;
        assert(row.geometryRevision == revision && row.body.bodyGeneration == first.body.bodyGeneration);
        assert(events.size() == 1 && events[0].type == PLANCK_ACTOR_CHANGED);
        PlanckBodyGeometry geometry{sizeof(geometry)};
        std::vector<PlanckShapeChild> children(count, PlanckShapeChild{sizeof(PlanckShapeChild)});
        uint32_t needed = 0;
        assert(GetCompoundGeometryAPI()->CopyBodyGeometry(owner, first.body, &geometry, children.data(),
                                                         count, &needed) == PLANCK_OK);
        assert(needed == count && geometry.sample == row.sample && geometry.geometryRevision == revision);
        assert(children.back().index == count - 1 && children.back().enabled == part.children.back().state.enabled);
        assert(publish().geometryRevision == revision && events.empty());
    };
    makeList(20); checkChildren(20);
    makeList(2); checkChildren(2);
    part.children.back().state.enabled = 0; checkChildren(2);
    ++part.rootShape; checkChildren(2);
    ++part.world;
    const auto replacement = publish();
    assert(replacement.geometryRevision == 1 && replacement.body.actor.actorGeneration != first.body.actor.actorGeneration);
    PlanckActorPhysics actor{sizeof(actor)};
    PlanckBodyPhysics stale{sizeof(stale)};
    assert(api->CopyBodyPhysics(owner, first.body, &actor, &stale) == PLANCK_STALE);
    assert(api->ReleaseClient(owner) == PLANCK_OK);
}
void HitObservationCapacity() {
    Reset();
    const auto owner = Client("hit.observer");
    Events events{owner};
    assert(api->Subscribe(owner,PLANCK_HIT_CANDIDATE|PLANCK_HIT_FINALIZED,Event,&events,&events.sub)==PLANCK_OK);
    uint64_t first = 0;
    for (unsigned i=0; i<256; ++i) {
        const auto hit = Hit();
        assert(hit.hitId && hit.outcome==PLANCK_HIT_PENDING);
        if (!i) first=hit.hitId;
    }
    const auto unrecorded = Hit();
    assert(!unrecorded.hitId && unrecorded.outcome==PLANCK_HIT_PENDING && events.count==256);
    PlanckHitPolicy policy{sizeof(policy),PLANCK_HIT_CLUTTER,{}};
    PlanckToken lease=0;
    unsigned vetoes=0;
    assert(api->RegisterHitPolicy(owner,&policy,Deny,&vetoes,&lease)==PLANCK_OK);
    const auto vetoed=Hit();
    assert(!vetoed.hitId && vetoed.outcome==PLANCK_HIT_DENIED && vetoes==1 && events.count==256);
    FinishHit(first,true);
    assert(events.count==257 && Hit().hitId && events.count==259);
    assert(api->ReleaseClient(owner)==PLANCK_OK);
}
int main() {
    SampleClock();
    SelectedBodyPhysics();
    RefreshPublications();
    Lifecycle();
    CoherentSnapshotsAndLoading();
    HitPolicies();
    HitPolicyCandidate();
    HitObservationCapacity();
    Drainage();
    GeometryRequests();
    VerifyGeometryAdoption();
    PhysicalBridge();
    InvalidationDuringPolicy();
    std::cout << "PASS PLANCK production core, C consumer, lifecycle, coherent snapshots/loading, "
                 "shape refresh, hit gates, geometry commitments, native endpoint bridge, "
                 "cancellation interleavings and callback drainage\n";
}
