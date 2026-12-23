#pragma once
#include "race_progression.h"
#include "kernel/files.h"

// Only used when no native save location or observer is available at startup.
// These are local, unpaired sporting results. They never identify a save slot
// and cannot be fed to the ledger or grant a wager, horse sale or membership.
namespace horse_races::progression::local {
namespace fs=std::filesystem;
using Wins=std::bitset<kKeys.size()>;
inline fs::path File(const fs::path& root,Era era){
    return root/(era==Era::John?"John.wins":"Arthur.wins");
}
// Only store wins. Reconstruct the legal unlocks by replaying the ladder,
// including Arthur's side races. No file can grant administrative unlocks.
inline std::optional<State> Replay(Era era,Wins wins){
    if(era!=Era::John&&era!=Era::Arthur)return {};
    State result;
    for(const auto race:Order(era))if(wins.test(Index(race)))result.Win(era,race);
    for(std::size_t i=0;i<kKeys.size();++i)if(wins.test(i))result.Win(era,static_cast<Race>(i));
    if(result.For(era).won!=wins)return {};
    return result;
}
inline std::string Encode(Era era,Wins wins){
    return std::string(era==Era::Arthur?"TJC-1-Arthur\n":"TJC-1-John\n")+wins.to_string()+"\n"+(~wins).to_string()+"\n";
}
// Missing file = no wins. Corrupt/locked file = no authority to replace it.
inline std::optional<Wins> Read(const fs::path& root,Era era){
    if(root.empty()||(era!=Era::Arthur&&era!=Era::John))return {};
    const auto file=File(root,era);
    std::error_code error;
    const auto status=fs::symlink_status(file,error);
    if(status.type()==fs::file_type::not_found)return Wins{};
    if(error||!files::RegularFile(file))return {};
    auto bytes=Encode(era,{});
    std::ifstream input(file,std::ios::binary);
    if(!input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()))||input.peek()!=EOF)return {};
    const auto start=bytes.find('\n');
    if(start==std::string::npos||start+1+kKeys.size()>bytes.size())return {};
    const auto bits=bytes.substr(start+1,kKeys.size());
    if(bits.find_first_not_of("01")!=bits.npos)return {};
    const Wins wins(bits);
    if(bytes!=Encode(era,wins)||!Replay(era,wins))return {};
    return wins;
}
// One small file per protagonist. Locally earned wins can accumulate on disk,
// but only an explicit Resume action can bring them into a new session.
inline bool Record(const fs::path& root,Era era,Wins current){
    if(current.none()||!Replay(era,current))return false;
    const auto prior=Read(root,era);
    if(!prior)return false;
    const auto all=*prior|current;
    if(*prior==all)return true;
    if(!files::CanCreateDirectory(root))return false;
    std::error_code error;
    fs::create_directories(root,error);
    if(error||!files::UnredirectedDirectory(root))return false;
    const auto file=File(root,era);
    auto temporary=file;temporary+=".tmp";
    const auto status=fs::symlink_status(temporary,error);
    if(status.type()!=fs::file_type::not_found&&
       (error||!files::RegularFile(temporary)||fs::hard_link_count(temporary,error)!=1||error))return false;
    return files::ReplaceAtomically(file,Encode(era,all));
}
}
