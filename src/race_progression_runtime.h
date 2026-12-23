#pragma once
#include "race_progression.h"
#include "race_local_progress.h"
#include "game_natives.h"
#include "race_localization.h"
#include <functional>
#include <cstdint>
#include <cmath>

namespace horse_races::progression::runtime {
inline State state; // Refreshable view; the archive owns the authoritative state.
inline bool initialized=false,unsaved=false;
inline std::string status;
inline std::function<void(const std::string&)> log;
inline Era current_era=Era::None;
struct ArchiveView {std::uint64_t generation{};std::string encoded;bool writable=true;};
using ArchiveReader=std::function<std::optional<ArchiveView>()>;
using ArchiveWriter=std::function<bool(std::uint64_t,const std::string&,const std::string&)>;
using ArchiveIssueReader=std::function<std::string()>;
inline ArchiveReader archive_read;
inline ArchiveWriter archive_write;
inline ArchiveIssueReader archive_issue;
inline std::optional<ArchiveView> archive_view;
namespace detail {
// Separate from the public compatibility view: direct writes to `state` must
// never change the parsed archive used by a cache hit.
inline std::optional<State> parsed_archive;
inline std::string shown_archive_issue;
struct Session {
    bool observed{},loading{},can_start{},had_archive{};
    Era era=Era::None,last_era=Era::None;
    std::uint64_t generation{},id{};
    double now{};
    std::optional<double> missing_since;
    // Only seed from readable bytes of the same observed world generation.
    std::optional<State> last_known,temporary;
    bool won{},local{},local_error{},resumed{};
    local::Wins recorded;
};
inline Session session;
inline std::filesystem::path local_root;
inline void CheckpointLocal(local::Wins wins){
    session.local_error=!local::Record(local_root,session.era,wins);
    if(!session.local_error){
        session.recorded|=wins;
        session.resumed=session.recorded==wins;
    }
    if(log)log("local race checkpoint saved="+std::to_string(!session.local_error)+
        " wins="+std::to_string(wins.count()));
}
inline const char* LocalNotice(){
    if(session.local_error)return i18n::Text("Local results unavailable. Check the archives folder.",
        "本地赛果无法读写，请检查档案目录。");
    if(session.recorded.any()&&!session.resumed)
        return i18n::Text("No save linked. Resume local wins in F11 > Race Progress Control.",
            "未关联游戏存档。按 F11 打开赛马进度控制，可继续本地赛程。");
    return i18n::Text("No save linked. Wins are saved locally for this character.",
        "未关联游戏存档。胜场单独保存在此角色的本地赛程中。");
}
inline std::uint64_t sequence{};
inline std::function<void(const std::string&)> session_notice;
inline void ReportSession(const std::string& message){
    if(log)log(message);
    if(session_notice)session_notice(message);
}
inline const char* SessionWarning(){
    return i18n::Text("Save unavailable. Race progress lasts until reload or recovery.",
        "当前存档不可用。赛程仅在本次游玩有效，读档或恢复存档记录后失效。");
}
}
inline void SetSessionNoticeHandler(std::function<void(const std::string&)> handler){detail::session_notice=std::move(handler);}
inline std::uint64_t SessionId(){return detail::session.id;}
inline bool LocalMode(){return SessionId()&&detail::session.local;}
inline bool LocalWritable(){return LocalMode()&&!detail::session.local_error;}
inline int LocalWinCount(){
    return LocalMode()?static_cast<int>(detail::session.recorded.count()):-1;
}
inline void SetLocalResultsRoot(std::filesystem::path root){detail::local_root=std::move(root);}
// A normal fade, brief loss of control, or our own racing mission flag must not
// discard a running race. The owner supplies the actual load/online boundary.
inline void ObserveSession(std::uint64_t generation,Era era,bool loading,bool can_start,double seconds){
    auto& s=detail::session;
    current_era=era;
    if(s.observed&&(s.generation!=generation||(loading&&!s.loading&&!generation)||
        (era!=Era::None&&s.last_era!=Era::None&&era!=s.last_era))){
        const bool ended=s.won&&(!s.local||s.local_error);
        s={};
        if(ended)detail::ReportSession(i18n::Text("World changed. Session-only race results have ended.",
            "已切换游戏世界，上一轮临时赛果已结束。"));
    }
    if(loading||!can_start||era==Era::None||!std::isfinite(seconds)||seconds<s.now)s.missing_since.reset();
    s.observed=true;s.generation=generation;s.era=era;s.loading=loading;
    if(era!=Era::None)s.last_era=era;
    s.can_start=can_start&&!loading&&era!=Era::None&&std::isfinite(seconds);s.now=seconds;
}
inline void SetArchiveProvider(ArchiveReader read,ArchiveWriter write,ArchiveIssueReader issue={}){
    archive_read=std::move(read);archive_write=std::move(write);archive_issue=std::move(issue);archive_view.reset();
    detail::parsed_archive.reset();detail::shown_archive_issue.clear();state={};unsaved=false;status.clear();
    detail::local_root.clear();
    detail::session={};
}
inline std::string CurrentArchiveIssue(){
    try{return archive_issue?archive_issue():std::string{};}catch(...){return {};}
}
inline std::string StatusWithArchiveIssue(std::string fallback){
    const auto issue=CurrentArchiveIssue();return issue.empty()?std::move(fallback):issue;
}
inline bool Refresh(){
    auto& session=detail::session;
    const auto previous_generation=archive_view?archive_view->generation:0;
    const auto clear=[](){archive_view.reset();detail::parsed_archive.reset();state={};unsaved=false;};
    if(!initialized||session.loading){clear();return false;}
    const auto issue=CurrentArchiveIssue();
    if(!issue.empty())status=issue;
    else if(!detail::shown_archive_issue.empty()&&status==detail::shown_archive_issue)status.clear();
    detail::shown_archive_issue=issue;
    const auto unavailable=[&](){
        clear();
        status=issue.empty()?i18n::Text("Current save archive is not ready.","当前存档档案尚未就绪。"):issue;
        if(!session.observed||session.era==Era::None||current_era!=session.era)return false;
        const bool starting=!session.temporary;
        if(starting){
            if(!session.can_start||(session.had_archive&&!session.last_known))return false;
            if(!session.missing_since)session.missing_since=session.now;
            if(session.now-*session.missing_since<2.)return false;
            session.temporary=session.last_known.value_or(State{});
            session.id=++detail::sequence;session.won=false;
        }
        // Account discovery may have finished after the temporary ladder
        // opened. Retain this world's wins without importing any older ones.
        const bool begin_local=!session.local&&!session.generation&&!session.had_archive&&!detail::local_root.empty();
        if(begin_local){
            session.local=true;
            const auto recorded=local::Read(detail::local_root,session.era);
            session.local_error=!recorded;
            session.recorded=recorded.value_or(local::Wins{});
            if(recorded&&session.won)detail::CheckpointLocal(session.temporary->For(session.era).won);
        }
        if(starting||begin_local)detail::ReportSession(session.local?detail::LocalNotice():detail::SessionWarning());
        if(session.local)status=std::string(detail::LocalNotice())+"\n"+issue.substr(0,issue.find('\n'));
        else if(issue.empty())status=detail::SessionWarning();
        state=*session.temporary;return true;
    };
    try{
        const auto view=archive_read?archive_read():std::nullopt;
        if(!view||!view->generation)return unavailable();
        if(session.observed&&session.generation&&session.generation!=view->generation)return unavailable();
        if(archive_view&&detail::parsed_archive&&archive_view->generation==view->generation&&
           archive_view->encoded==view->encoded&&view->writable&&archive_write){
            if(session.observed&&!session.had_archive){
                session.had_archive=true;
                if(session.generation==view->generation)session.last_known=*detail::parsed_archive;
            }
            state=*detail::parsed_archive;unsaved=false;return true;
        }
        const auto parsed=State::Decode(view->encoded);
        if(!parsed)return unavailable();
        if(session.observed){
            session.had_archive=true;
            if(session.generation==view->generation)session.last_known=*parsed;
            else session.last_known.reset();
        }
        if(!view->writable||!archive_write)return unavailable();
        const bool replaced_wins=session.temporary&&session.won&&(!session.local||session.local_error);
        session.temporary.reset();session.id=0;session.won=false;session.missing_since.reset();
        if(previous_generation!=view->generation&&issue.empty())status.clear();
        archive_view=view;detail::parsed_archive=*parsed;state=*parsed;unsaved=false;
        if(replaced_wins){
            status=i18n::Text("Saved race progress restored. Session-only results have ended.",
                "已恢复此存档的赛程，本次临时赛果已结束。");
            detail::ReportSession(status);
        }
        return true;
    }catch(...){return unavailable();}
}
// Never retry an old cached state into a later loaded world. The archive writer
// must atomically compare generation AND prior bytes before accepting replacement.
inline bool Commit(const State& replacement){
    if(!archive_view||!archive_write)return false;
    const auto expected=*archive_view;const auto bytes=replacement.Encode();
    if(!Refresh()||!archive_view||archive_view->generation!=expected.generation||archive_view->encoded!=expected.encoded)return false;
    bool accepted=false;
    try{accepted=archive_write(expected.generation,expected.encoded,bytes);}catch(...){}
    const bool ready=Refresh();
    return accepted&&ready&&archive_view&&archive_view->generation==expected.generation&&archive_view->encoded==bytes;
}
inline std::function<bool(Era)> membership_provider;
inline std::function<void(std::optional<Race>)> notice_handler;
inline void SetNoticeHandler(std::function<void(std::optional<Race>)> handler){notice_handler=std::move(handler);}
inline void SetMembershipProvider(std::function<bool(Era)> provider){membership_provider=std::move(provider);}
inline bool EffectiveBetting(Era era){
    return (era==Era::Arthur||era==Era::John)&&membership_provider&&membership_provider(era);
}
inline Era ObserveEra(){
    const auto player=PLAYER::PLAYER_PED_ID();
    return player&&ENTITY::DOES_ENTITY_EXIST(player)?world::ProtagonistOf(ENTITY::GET_ENTITY_MODEL(player)):Era::None;
}
inline Era RealEra(){return initialized?current_era:ObserveEra();}
inline bool HonoraryMembershipEligible(Era era){return initialized&&Refresh()&&archive_view&&era==RealEra()&&state.HonoraryMembershipEligible(era);}
inline void Initialize(const std::string&,std::function<void(const std::string&)> logger){
    // The old global progress.ini is deliberately neither read nor written.
    detail::session={};initialized=true;state={};unsaved=false;archive_view.reset();log=std::move(logger);status.clear();current_era=ObserveEra();Refresh();
}
inline bool Open(std::string_view key){
    if(!initialized)return true; // Isolated native diagnostic fixtures only.
    if(!Refresh())return false;
    const auto race=Find(key);return race&&state.Open(RealEra(),*race);
}
inline bool Betting(){return !initialized||(Refresh()&&archive_view&&EffectiveBetting(RealEra()));}
inline bool Camp(){return !initialized||(Refresh()&&state.Camp(RealEra()));}
inline void ClearHonoraryQualification(){
    if(!initialized||!Refresh()||!archive_view)return;
    auto replacement=state;
    if(!replacement.ClearHonoraryQualification(RealEra()))return;
    if(Commit(replacement)){if(log)log("honorary membership qualification cleared in current archive");}
    else status=StatusWithArchiveIssue(i18n::Text("Current save archive did not accept the change.","当前存档档案未接受此更改。"));
}
inline void Win(std::string_view key,bool practice,bool substituted_host,std::uint64_t entry_session=0){
    if(!initialized||!Refresh()||SessionId()!=entry_session)return;
    const auto race=Find(key);const auto era=RealEra();
    if(!race||era==Era::None)return;
    const auto before=state.For(era);auto replacement=state;
    if(!replacement.Win(era,*race,practice,substituted_host))return;
    bool saved=false;
    if(entry_session){
        auto& session=detail::session;
        session.temporary=replacement;session.won=true;state=replacement;saved=true;
        if(session.local){
            detail::CheckpointLocal(replacement.For(era).won);
            if(session.local_error)detail::ReportSession(detail::LocalNotice());
        }
    }else {
        saved=Commit(replacement);
        status=StatusWithArchiveIssue(i18n::Text(saved?"Victory recorded.":"Current save archive did not accept the victory.",saved?"胜绩已记入赛程。":"当前存档档案未接受此胜绩。"));
    }
    if(saved&&notice_handler){
        const auto opened=state.For(era).unlocked&~before.unlocked;
        for(std::size_t i=0;i<kKeys.size();++i)if(opened.test(i))notice_handler(static_cast<Race>(i));
        if(!entry_session&&!before.honorary&&state.HonoraryMembershipEligible(era))notice_handler(std::nullopt);
    }
    if(log)log("progression victory station="+std::string(key)+" accepted="+std::to_string(saved));
}
inline ActionResult Perform(Action action,bool busy){
    if(!initialized||action==Action::None)return ActionResult::Ignored;
    const bool ready=Refresh();const auto era=RealEra();
    if(action==Action::ResumeLocal){
        if(!ready||!LocalMode()||busy||era==Era::None||!detail::session.can_start)return ActionResult::Blocked;
        auto& session=detail::session;
        const auto recorded=local::Read(detail::local_root,era);
        if(!recorded){session.local_error=true;return ActionResult::Blocked;}
        if(recorded->none())return ActionResult::Unchanged;
        const auto progress=local::Replay(era,*recorded|state.For(era).won);
        if(!progress)return ActionResult::Blocked;
        session.recorded=*recorded;session.resumed=true;
        session.local_error=(progress->For(era).won!=*recorded&&!local::Record(detail::local_root,era,progress->For(era).won));
        if(!session.local_error)session.recorded=progress->For(era).won;
        session.temporary=*progress;state=*progress;
        if(log)log("local race checkpoint resumed by player, no save binding");
        return ActionResult::Applied;
    }
    if(ready&&SessionId()){if(!LocalMode())status=detail::SessionWarning();return ActionResult::Blocked;}
    const auto report=[&](ActionResult result){
        if(log)log("race progression action="+std::to_string(static_cast<int>(action))+" result="+std::to_string(static_cast<int>(result))+" archive_ready="+std::to_string(archive_view.has_value()));
        return result;
    };
    if(!ready||busy||era==Era::None){
        status=StatusWithArchiveIssue(!ready?i18n::Text("Current save archive is not ready.","当前存档档案尚未就绪。"):
            i18n::Text("Finish the current event before changing progress.","请先结束当前活动，再调整赛马进度。"));
        return report(ActionResult::Blocked);
    }
    auto replacement=state;
    if(action==Action::Reset)replacement={};
    else if(action==Action::UnlockNext)replacement.UnlockNext(era);
    else if(action==Action::LockPrevious)replacement.LockPrevious(era);
    else if(action==Action::UnlockAll)replacement.UnlockAll(era);
    if(replacement==state){
        status=StatusWithArchiveIssue(action==Action::Reset||action==Action::LockPrevious?i18n::Text("Already at first progression step.","已是初始进度。"):
            i18n::Text("All available race progress is already open.","全部赛马进度已开放。"));
        return report(ActionResult::Unchanged);
    }
    if(!Commit(replacement)){
        status=StatusWithArchiveIssue(i18n::Text("Current save archive did not accept the change.","当前存档档案未接受此更改。"));
        return report(ActionResult::Blocked);
    }
    if(action==Action::Reset)status=i18n::Text("Both campaigns reset. Only Mary-Beth's duel is open.","两位主角赛程已重置，仅开放玛丽贝思对决赛。");
    else if(action==Action::UnlockAll)status=i18n::Text("All races completed. Sell a winning racehorse to qualify for free enrollment.","全部赛事已完成；成功出售有胜绩的马后，可免费入会。");
    else if(action==Action::UnlockNext)status=i18n::Text("Race progress advanced by one step.","已推进一条赛马进度。");
    else status=i18n::Text("Race progress moved back by one step.","已回退一条赛马进度。");
    status=StatusWithArchiveIssue(std::move(status));
    return report(ActionResult::Applied);
}
inline void Tick(double,Era era){current_era=era;if(initialized)Refresh();}
inline void Tick(double seconds){Tick(seconds,ObserveEra());}
inline std::string CountSummary(bool victories){
    const auto era=RealEra();if(!initialized||era==Era::None||!Refresh())return "--";
    std::size_t total=0,count=0;const auto& entries=victories?state.For(era).won:state.For(era).unlocked;
    for(std::size_t i=0;i<kKeys.size();++i)if(Eligible(era,static_cast<Race>(i))){++total;if(entries.test(i))++count;}
    return std::string(victories?i18n::Text("Won ","获胜 "):i18n::Text("Open ","开放 "))+std::to_string(count)+"/"+std::to_string(total);
}
inline std::string Summary(){
    auto summary=CountSummary(false);
    if(SessionId()&&summary!="--")summary+=LocalWritable()?
        i18n::Text(" (local)","（本地）"):i18n::Text(" (session only)","（仅本次）");
    return summary;
}
inline std::string WinSummary(){return CountSummary(true);}
} // namespace horse_races::progression::runtime
