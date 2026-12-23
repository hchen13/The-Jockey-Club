// Staged save archive activation, binding action handling and observer pumping.
// Included at the original definition site; declaration and initialization order are preserved.
bool StageArchive(std::uint32_t slot,const std::string& game_sha) {
    const LedgerFaultStage stage("ledger archive: read primary slot");
    auto& s=S();
    auto found=ArchiveStore(false).ResolveSlot(s.profile,slot,game_sha);
    bool recovery=false;
    if(found.status!=LookupStatus::Loaded){
        horse_diagnostics::MarkFaultStage("ledger archive: read recovery slot");
        auto alternative=ArchiveStore(true).ResolveSlot(s.profile,slot,game_sha);
        if(alternative.status==LookupStatus::Loaded){found=std::move(alternative);recovery=true;}
        else if(found.status==LookupStatus::IoError||alternative.status==LookupStatus::IoError||
                alternative.status==LookupStatus::Corrupt){
            Quarantine("archive location unavailable slot="+std::to_string(slot)+" "+found.error+" "+alternative.error);
            s.archive_issue=i18n::Text("Saved racing records could not be opened. Check archive access and reload.",
                "无法打开赛马记录。请检查档案访问权限后重新载入存档。");return false;
        }else if(found.status==LookupStatus::Corrupt||found.current_binding||alternative.current_binding){
            // Both stores have been checked for this exact native save. Never
            // replace the bad primary, nor borrow another slot's healthy data.
            Log("starting separate recovery campaign slot="+std::to_string(slot)+" primary="+found.error);
            found=std::move(alternative);recovery=true;
        }
    }
    horse_diagnostics::MarkFaultStage("ledger archive: prepare restore");
    SelectArchiveStore(recovery);
    s.restore_previous=found.current_binding;
    s.create_restore=found.status==LookupStatus::Missing;
    if(s.create_restore){
        const auto revision=NewArchiveRevision();
        if(!revision.Valid()){Unbind("archive identity generation failed");return false;}
        s.restoring=Snapshot{revision,std::nullopt,Evidence::EmptyBaseline,{},{},{},progression::State{}.Encode()};
        s.restore_slot=SlotBinding{revision,slot,game_sha,found.current_binding?found.current_binding->generation+1:1};
        s.restore_origin=recovery?"independent recovery; initial archive":"first use; initial archive";
    }else{
        s.restoring=found.snapshot;s.restore_slot=found.binding;
        s.restore_origin=recovery?"matching independent recovery archive":
            found.binding==found.current_binding?"matching slot archive":"matching previous slot archive";
    }
    horse_diagnostics::MarkFaultStage("ledger archive: decode progression");
    if(!s.restoring || !s.restoring->progression || !progression::State::Decode(*s.restoring->progression)){
        Unbind("archive campaign invalid slot="+std::to_string(slot));return false;
    }
    std::string error;
    horse_diagnostics::MarkFaultStage("ledger archive: retain snapshot");
    if(!s.store->HoldSnapshot(*s.restoring,error)){
        Unbind("archive baseline retention failed: "+error);return false;
    }
    if(!RefreshArchivePins("archive staging")){Unbind("archive staging retention failed");return false;}
    s.ready_since=0;return true;
}
bool ActivateStagedArchive() {
    auto& s=S();if(!s.restoring||!s.restore_slot)return false;
    auto snapshot=*s.restoring;auto binding=*s.restore_slot;
    const auto origin=s.restore_origin;bool created_recovery=false;
    if(!RefreshArchivePins("archive activation"))return false;
    if(s.create_restore){
        std::string error;
        // Publish the empty baseline only for the proven loaded source. If an
        // early autosave has already replaced that file, retain its logical base
        // without pairing the old bytes to the new file; the save gets its own freeze.
        enum class SourceState { Matching, Changed, Unsafe };
        auto source_state=SourceState::Unsafe;
        const auto inspectSource=[&](){
            const auto observed=save_observer::ReadNow();PullObservations();
            if(!observed.healthy||observed.raw.pending||observed.raw.load_state||
                std::any_of(s.observations.begin(),s.observations.end(),[](const auto& item){
                    return !item.healthy||item.raw.pending||item.raw.load_state;
                }))return source_state=SourceState::Unsafe;
            const auto disk=ReadSlot(binding.slot);
            if(!disk)return source_state=SourceState::Unsafe;
            return source_state=disk->sha256==binding.game_sha256?SourceState::Matching:SourceState::Changed;
        };
        // A concurrent repair can make the authoritative records readable
        // during staging. Give that exact match priority over an empty rescue.
        const auto primaryReady=[&](){return s.using_recovery&&
            ArchiveStore(false).ResolveSlot(s.profile,binding.slot,binding.game_sha256).status==LookupStatus::Loaded;};
        const auto sameSource=[&](){return inspectSource()==SourceState::Matching&&!primaryReady();};
        if(inspectSource()==SourceState::Unsafe)return false;
        auto written=source_state==SourceState::Matching?
            s.store->PublishSlot(snapshot,binding,s.restore_previous,error,sameSource):WriteResult::Conflict;
        if(written==WriteResult::Conflict && source_state==SourceState::Changed){
            // The loaded source can be overwritten by an early autosave while
            // this baseline is being published. Only that proven same-world
            // byte change permits an unpaired logical base; CAS/I/O/corruption
            // and a new load must not be converted into a successful restore.
            const auto current=s.store->LookupSlot(s.profile,binding.slot);
            if((current.status==LookupStatus::Loaded||current.status==LookupStatus::Missing)&&
                current.binding==s.restore_previous&&inspectSource()==SourceState::Changed)
                written=s.store->HoldSnapshot(snapshot,error)?WriteResult::AlreadyPresent:WriteResult::Error;
        }
        created_recovery=s.using_recovery&&written==WriteResult::Written;
        if(written!=WriteResult::Written && written!=WriteResult::AlreadyPresent){
            // If the exact save was just paired/repaired by another writer,
            // adopt its validated snapshot, never the losing initial snapshot.
            if(inspectSource()==SourceState::Matching){
                const bool use_primary=primaryReady();
                auto& winner=use_primary?ArchiveStore(false):*s.store;
                const auto existing=winner.ResolveSlot(s.profile,binding.slot,binding.game_sha256);
                if(existing.status==LookupStatus::Loaded&&existing.snapshot&&existing.binding&&
                   inspectSource()==SourceState::Matching){
                    snapshot=*existing.snapshot;binding=*existing.binding;
                    if(use_primary)SelectArchiveStore(false);
                    written=WriteResult::AlreadyPresent;
                }
            }
            if(written!=WriteResult::AlreadyPresent){
                Unbind("archive initialization failed: "+error);WarnArchiveSave();return false;
            }
        }
    }
    RevokeArchiveMirror();
    if(!s.ledger.Restore(snapshot)){Unbind("archive validation failed during restore");return false;}
    if(created_recovery)s.recovery_notice=s.timeline;
    s.market_blocked_timeline.reset();s.market_blocked_event.clear();
    s.suspended.reset();s.active_slot=binding;s.restoring.reset();s.restore_slot.reset();s.restore_previous.reset();
    s.create_restore=false;s.restore_origin.clear();s.archive_issue.clear();s.waiting_world=!WorldReady();
    s.mutation_tick=GetTickCount64();s.last_horse.clear();
    s.store->RetireUnpinnedJournals();
    RefreshArchivePins("archive activation complete");
    Log("archive restored slot="+std::to_string(binding.slot)+" game_sha="+binding.game_sha256+
        " archive="+snapshot.revision.sha256+" wins="+std::to_string(snapshot.wins.size())+
        " sales="+std::to_string(snapshot.sales.size())+" memberships="+std::to_string(snapshot.memberships.size())+
        " timeline="+std::to_string(s.timeline)+" origin="+origin);
    return true;
}
#include "horse_ledger_runtime_write_candidate.inl"

void Handle(const binding::Action& action,bool slotlessCheckpoint=false) {
    auto& s=S();using binding::Kind;
    if(!(slotlessCheckpoint&&action.kind==Kind::PackRequested)){
        const bool world_change=action.kind==Kind::LoadBegin||action.kind==Kind::LoadCandidate||
            action.kind==Kind::LoadFailed||action.kind==Kind::Uncertain;
        if(world_change)s.first_use_possible=false;
        else if(s.startup_pending)s.first_use_possible=save_startup_probe::StopIfSourceUnobserved();
        s.first_use_since=0;
        CloseStartup("manual/save protocol activity kind="+std::to_string(static_cast<int>(action.kind)));
    }
    switch(action.kind){
    case Kind::LoadBegin: {
        ++s.timeline;s.opening_handled=true;
        const auto before=action.slot<16?s.cache[action.slot]:std::nullopt;
        Quarantine("load begin slot="+std::to_string(action.slot));
        s.loading=Loading{action.slot,action.request_tick_ms,before};
        break;
    }
    case Kind::LoadCandidate: {
        const auto loading=s.loading;s.loading.reset();
        const auto after=ReadSlot(action.slot);
        if(action.slot<16)s.cache[action.slot]=after;
        if(!loading||loading->slot!=action.slot||!loading->before||!after||
            loading->before->read_end_tick_ms>loading->request||after->read_start_tick_ms<action.tick_ms||
            loading->before->sha256!=after->sha256){Unbind("load file changed or pre-load evidence missing");break;}
        if(!StageArchive(action.slot,after->sha256))break;
        Log("restore staged slot="+std::to_string(action.slot)+" sha="+after->sha256+
            " wins="+std::to_string(s.restoring->wins.size()));
        break;
    }
    case Kind::LoadFailed:
        s.loading.reset();Quarantine("explicit load failure");break;
    case Kind::Uncertain:
        ++s.timeline;s.loading.reset();Quarantine("save observation uncertain: "+action.reason);break;
    case Kind::SaveCaptureUncertain:
        s.packs.clear();RefreshArchivePins("save capture rejection");
        Log("save captures discarded; working archive retained: "+action.reason);break;
    case Kind::PackRequested: {
        if(s.sale_in_progress||s.cash_in_progress){s.packs.erase(action.pack_counter);Log("pack rejected: economic mutation in progress");break;}
        // The proven loaded archive can be captured before the fade-in finishes.
        // Its data is already known; trading and race starts still wait for the world.
        const bool restored=s.restoring && ActivateStagedArchive();
        const auto frozen=s.ledger.Freeze();
        if(!frozen)break;
        if(!restored && s.mutation_tick>=action.tick_ms){s.packs.erase(action.pack_counter);Log("pack rejected: ledger mutation overlaps request");break;}
        if(s.packs.size()>=8)s.packs.clear();
        s.packs.insert_or_assign(action.pack_counter,Pack{*frozen,action.tick_ms});
        if(!RefreshArchivePins("serializer capture")){s.packs.erase(action.pack_counter);break;}
        Log("pack candidate counter="+std::to_string(action.pack_counter)+" wins="+std::to_string(frozen->wins.size())+
            " epoch="+std::to_string(frozen->epoch)+" mutation="+std::to_string(frozen->mutation)+
            " request_tick="+std::to_string(action.tick_ms));
        break;
    }
    case Kind::WriteBegin:
        Log("write begin slot="+std::to_string(action.slot)+" pack="+std::to_string(action.pack_counter));break;
    case Kind::WriteRejected:
        // An unproven/failed save does not change the loaded world. Preserve its
        // working wins and cash timeline; only this disk association is refused.
        s.packs.erase(action.pack_counter);
        RefreshArchivePins("save rejection");
        Log("save candidate rejected; working wins retained: "+action.reason);break;
    case Kind::WriteCandidate: HandleWriteCandidate(action);break;
    }
}
void Pump(bool synchronous=false,bool checkOpening=false) {
    auto& s=S();if(!s.enabled||s.pumping)return;
    s.pumping=true;
    try{
        if(synchronous)save_observer::ReadNow();
        PullObservations();
        if(checkOpening)CheckStoryOpening();
        while(!s.observations.empty()){
            const auto observation=std::move(s.observations.front());s.observations.pop_front();
            Log("observer "+Describe(observation));
            const LedgerFaultStage stage("ledger pump: decode observation");
            for(const auto& action:s.detector.Consume(observation)){
                horse_diagnostics::MarkFaultStage("ledger pump: dispatch observation");
                if(action.kind==binding::Kind::WriteRejected || action.kind==binding::Kind::Uncertain)
                    Log("observation rejected reason="+action.reason+" "+Describe(observation));
                const bool slotless=s.startup_pending&&observation.raw.save_slot==std::numeric_limits<std::uint32_t>::max()&&!Busy(observation);
                Handle(action,slotless);
            }
            s.handled_sequence=observation.sequence;
        }
        if(s.restoring && WorldReady()&&!Busy(save_observer::Latest()))ActivateStagedArchive();
        if(s.waiting_world && WorldReady()&&!Busy(save_observer::Latest()))s.waiting_world=false;
    }catch(const std::exception& e){Disable(std::string("runtime exception: ")+e.what());}
    s.pumping=false;
    try{OfferArchiveMirror();}catch(...){RevokeArchiveMirror();}
}
