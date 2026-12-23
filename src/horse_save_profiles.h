#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace horse_races::save_profiles {
namespace fs=std::filesystem;

inline wchar_t UpperHex(wchar_t c) {return c>=L'a'&&c<=L'f'?c-(L'a'-L'A'):c;}
inline bool IsProfile(std::wstring_view name) {
    return name.size()==8&&std::all_of(name.begin(),name.end(),[](wchar_t c){
        c=UpperHex(c);return (c>=L'0'&&c<=L'9')||(c>=L'A'&&c<=L'F');
    });
}
inline bool SameName(std::wstring_view name,std::wstring_view requested){
    return requested.empty()||std::equal(name.begin(),name.end(),requested.begin(),requested.end(),
        [](wchar_t a,wchar_t b){return UpperHex(a)==UpperHex(b);});
}
// A short or extended numeric ID alone is not proof of a player profile.
// Require a primary Story Mode slot. Ignore backup files and folders.
inline bool AlternateId(std::wstring_view name){
    const auto digit=[](wchar_t c){return c>=L'0'&&c<=L'9';};
    return !name.empty()&&name.size()<=20&&std::any_of(name.begin(),name.end(),digit)&&
        std::all_of(name.begin(),name.end(),[&](wchar_t c){
            c=UpperHex(c);return digit(c)||(name.size()<=16&&c>=L'A'&&c<=L'F');
        });
}
inline bool HasPrimarySlot(const fs::path& folder,std::error_code& error){
    for(int i=15;i>=0;--i){
        const auto file=folder/(L"SRDR"+std::to_wstring(30000+i));
        const auto status=fs::symlink_status(file,error);
        if(status.type()==fs::file_type::not_found){error.clear();continue;}
        if(error)return false;
        if(fs::is_regular_file(status))return true;
    }
    return false;
}
// Preserve the actual spelling of existing profile IDs and keep empty standard
// folders eligible for a new story's first save. Do not pick by modification date.
inline std::vector<fs::path> Directories(const fs::path& root,std::wstring_view requested={},
                                         std::error_code* failure=nullptr) {
    std::vector<fs::path> matches;
    std::error_code error;
    for(fs::directory_iterator it(root,error),end;!error&&it!=end;it.increment(error)){
        const auto name=it->path().filename().wstring();
        if(!SameName(name,requested)||(!IsProfile(name)&&!AlternateId(name)))continue;
        const bool directory=it->is_directory(error);
        if(error)break;
        if(!directory)continue;
        if(IsProfile(name)||HasPrimarySlot(it->path(),error))matches.push_back(it->path());
        if(error)break;
    }
    if(failure)*failure=error;
    if(error)return {};
    std::sort(matches.begin(),matches.end());
    return matches;
}
// Only primary slots count. A copy in another profile, even with identical
// bytes, cannot identify an account. An unreadable candidate is ambiguous.
inline fs::path UniqueSlotOwner(const std::vector<fs::path>& directories,const fs::path& slot_name) {
    fs::path owner;
    for(const auto& directory:directories){
        std::error_code error;
        const auto status=fs::status(directory/slot_name,error);
        if(status.type()==fs::file_type::not_found)continue;
        if(error||!fs::is_regular_file(status)||!owner.empty())return {};
        owner=directory;
    }
    return owner;
}
}
