#pragma once
#include "horse_save_profiles.h"
#include "horse_race_ledger_store.h"
#include <windows.h>
#include <shlobj.h>
#include <memory>

namespace horse_races::save_profiles {
// All readers (startup proof, script and background writer) must identify a
// profile the same way. Preserve v2 keys for conventional eight-digit IDs.
// Nonstandard folders may share a leaf name. Do not log their full paths.
inline std::string ArchiveKey(const fs::path& directory){
    const auto name=directory.filename().wstring();
    if(IsProfile(name))return directory.filename().string();
    const auto path=directory.lexically_normal().wstring();
    if(path.empty())return {};
    const auto digest=horse_ledger::Sha256({reinterpret_cast<const std::uint8_t*>(path.data()),path.size()*sizeof(wchar_t)});
    return digest.empty()?std::string{}:"custom-"+digest;
}
struct Location {
    fs::path root;
    std::wstring requested;
    bool direct{};
    std::error_code error;
    std::vector<fs::path> Candidates(std::error_code& failure)const{
        failure=error;
        if(failure||root.empty())return {};
        if(!direct)return Directories(root,requested,&failure);
        if(!SameName(root.filename().wstring(),requested)||!HasPrimarySlot(root,failure))return {};
        return {root};
    }
};
// SaveDirectory must point directly to SRDR30000..15. Never fall through
// to an unrelated account if a configured location is invalid or missing.
inline Location Locate(const fs::path& ini,std::wstring requested){
    Location source;
    source.requested=std::move(requested);
    std::wstring value(2048,L'\0');
    const auto size=GetPrivateProfileStringW(L"HorseLedger",L"SaveDirectory",L"",value.data(),
        static_cast<DWORD>(value.size()),ini.c_str());
    if(size){
        source.direct=true;
        if(size>=value.size()-1){
            source.error=std::make_error_code(std::errc::filename_too_long);return source;
        }
        value.resize(size);
        auto path=fs::path(value).lexically_normal();
        if(!path.has_filename())path=path.parent_path();
        if(!path.is_absolute()||path.root_name().native().size()!=2||path==path.root_path()||
           value.find_first_of(L"*?<>|\"")!=value.npos||value.find(L':',2)!=value.npos){
            source.error=std::make_error_code(std::errc::invalid_argument);return source;
        }
        source.root=std::move(path);
    }else{
        PWSTR folder{};
        const auto hr=SHGetKnownFolderPath(FOLDERID_Documents,0,nullptr,&folder);
        std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> owned(folder,&CoTaskMemFree);
        if(FAILED(hr)||!folder){source.error=std::make_error_code(std::errc::no_such_file_or_directory);return source;}
        source.root=fs::path(folder)/L"Rockstar Games"/L"Red Dead Redemption 2"/L"Profiles";
    }
    return source;
}
}
