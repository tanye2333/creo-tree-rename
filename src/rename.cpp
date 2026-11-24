#include "rename.hpp"
#define NOMINMAX
#include <windows.h>
#include <ProArray.h>
#include <ProFamtable.h>
#include <ProFaminstance.h>
#include <ProUtil.h>
#include <algorithm>
#include <set>
#include <map>
#include <fstream>
#include <cwctype>
#include <sstream>

namespace rename_tool {
void check(ProError s, const Text& action) {
    if(s != PRO_TK_NO_ERROR) throw Error{action + L"（Creo " + std::to_wstring(s) + L"）"};
}
Text normalize(Text s) {
    std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){ return (wchar_t)towupper(c); });
    return s;
}
Model describe(ProMdl h) {
    ProMdlName name{}; ProPath origin{}; ProMdlfileType type;
    check(ProMdlMdlnameGet(h,name),L"读取模型名称");
    check(ProMdlFiletypeGet(h,&type),L"读取文件类型");
    check(ProMdlOriginGet(h,origin),L"读取文件来源");
    Text ext;
    switch(type) {
        case PRO_MDLFILE_PART: ext=L"PRT"; break;
        case PRO_MDLFILE_ASSEMBLY: ext=L"ASM"; break;
        case PRO_MDLFILE_DRAWING: ext=L"DRW"; break;
        default: throw Error{L"请选择本地 Creo 零件或装配。"};
    }
    fs::path path(origin);
    if(!path.is_absolute() || !fs::is_directory(path.parent_path()))
        throw Error{Text(name) + L" 没有本地模型路径，请先保存到本地。"};
    return {h,type,normalize(name),ext,path.parent_path()};
}
Text validateName(Text s, const Model& m) {
    auto tail=L"." + m.ext;
    s=normalize(s);
    if(s.size()>tail.size() && s.substr(s.size()-tail.size())==tail) s.resize(s.size()-tail.size());
    if(s.empty() || s.size()>=PRO_NAME_SIZE || s.find_first_of(L" .\\/:*?\"<>|\t\r\n")!=Text::npos)
        throw Error{L"请输入 1 至 "+std::to_wstring(PRO_NAME_SIZE-1)+L" 个字符的模型名，不含空格、点或路径符号。"};
    if(s==L"CON" || s==L"NUL" || s==L"AUX" || s==L"PRN" ||
       (s.size()==4 && (s.substr(0,3)==L"COM" || s.substr(0,3)==L"LPT") && s[3]>=L'1' && s[3]<=L'9'))
        throw Error{L"该名称为 Windows 保留名。"};
    return s;
}
void stage(Queue& q, const Model& m, Text value) {
    auto name=validateName(value,m);
    auto it=std::find_if(q.begin(),q.end(),[&](const Entry& e){return e.source.handle==m.handle;});
    if(it!=q.end()) {
        if(name==m.name) q.erase(it);
        else it->target=name;
    } else if(name!=m.name) q.push_back({m,name});
}
static bool isVersion(const fs::path& path, const Text& base) {
    Text f=normalize(path.filename().wstring());
    if(f==base) return true;
    Text prefix=base+L".";
    return f.size()>prefix.size() && f.compare(0,prefix.size(),prefix)==0 &&
           f.find_first_not_of(L"0123456789",prefix.size())==Text::npos;
}
static std::vector<fs::path> versions(const Model& m, const Text& stem) {
    std::vector<fs::path> files;
    for(auto& f: fs::directory_iterator(m.dir))
        if(f.is_regular_file() && isVersion(f.path(),stem+L"."+m.ext)) files.push_back(f.path());
    return files;
}
static ProMdl loaded(const Text& name, ProMdlfileType type) {
    ProMdlName n{}; wcscpy_s(n,name.c_str()); ProMdl h=nullptr;
    auto s=ProMdlnameInit(n,type,&h);
    if(s==PRO_TK_E_NOT_FOUND || s==PRO_TK_BAD_INPUTS || s==PRO_TK_NOT_EXIST) return nullptr;
    check(s,L"检查会话名称 "+name); return h;
}
static void verifyIdentity(const Model& m) {
    if(loaded(m.name,m.type)!=m.handle) throw Error{L"模型已关闭或改名，请清除这条暂存记录："+m.filename()};
    auto now=describe(m.handle);
    if(!fs::equivalent(now.dir,m.dir)) throw Error{L"模型来源目录已变更："+m.filename()};
}
struct CreoArray {
    ProArray ptr=nullptr;
    ~CreoArray(){ if(ptr) ProArrayFree(&ptr); }
};
using Graph=std::map<ProMdl,std::set<ProMdl>>;
static Graph dependencies() {
    Graph g;
    for(auto type:{PRO_MDL_ASSEMBLY,PRO_MDL_DRAWING}) {
        ProMdl* parents=nullptr; int count=0;
        auto s=ProSessionMdlList(type,&parents,&count);
        CreoArray owner{(ProArray)parents};
        if(s==PRO_TK_E_NOT_FOUND) continue;
        check(s,L"列出已加载的父模型");
        for(int i=0;i<count;++i) {
            ProMdlnameShortdata* names=nullptr; ProMdlfileType* types=nullptr; int n=0;
            check(ProMdlDependenciesCleanup(parents[i]),L"刷新装配引用");
            s=ProMdlDependenciesDataList(parents[i],&names,&types,&n);
            CreoArray nameOwner{(ProArray)names},typeOwner{(ProArray)types};
            if(s==PRO_TK_E_NOT_FOUND) continue;
            check(s,L"读取装配引用");
            for(int j=0;j<n;++j) {
                if(types[j]!=PRO_MDLFILE_PART && types[j]!=PRO_MDLFILE_ASSEMBLY) continue;
                if(auto h=loaded(names[j].name,types[j])) g[parents[i]].insert(h);
            }
        }
    }
    return g;
}
static bool contains(const Graph& g, ProMdl p, ProMdl child, std::set<ProMdl>& seen) {
    if(p==child) return true;
    if(!seen.insert(p).second) return false;
    auto it=g.find(p); if(it==g.end()) return false;
    for(auto h:it->second) if(contains(g,h,child,seen)) return true;
    return false;
}
static void writable(const Model& m) {
    ProBoolean ok=PRO_B_FALSE;
    check(ProMdlIsModifiable(m.handle,PRO_B_FALSE,&ok),L"检查可写性 "+m.filename());
    if(!ok) throw Error{L"模型只读："+m.filename()};
    auto files=versions(m,m.name);
    if(files.empty()) throw Error{L"找不到原始本地文件："+m.filename()};
    for(const auto& f:files) if(GetFileAttributesW(f.c_str())&FILE_ATTRIBUTE_READONLY)
        throw Error{L"版本文件只读："+f.wstring()};
}
static void moveModel(const Model& m, const Text& name) {
    ProPath dir{}; wcscpy_s(dir,m.dir.c_str());
    check(ProDirectoryChange(dir),L"切换模型目录 "+m.dir.wstring());
    ProMdlName n{}; wcscpy_s(n,name.c_str());
    check(ProMdlnameRename(m.handle,n),L"重命名为 "+name);
}
struct WorkingDirectory {
    ProPath original{};
    WorkingDirectory(){check(ProDirectoryCurrentGet(original),L"读取工作目录");}
    ~WorkingDirectory(){ProDirectoryChange(original);}
};
struct BatchLock {
    HANDLE h=CreateMutexW(nullptr,FALSE,L"Local\\CreoTreeRenameCommit");
    BatchLock() {
        if(!h) throw Error{L"无法锁定本次改名操作。"};
        auto r=WaitForSingleObject(h,0);
        if(r!=WAIT_OBJECT_0 && r!=WAIT_ABANDONED) { CloseHandle(h); throw Error{L"另一个 Creo 会话正在提交，请稍后重试。"}; }
    }
    ~BatchLock(){ReleaseMutex(h); CloseHandle(h);}
};
static Text uniqueId() {
    GUID id{}; if(CoCreateGuid(&id)!=S_OK) throw Error{L"无法生成暂用名。"};
    wchar_t b[40]; StringFromGUID2(id,b,40); Text s(b);
    s.erase(std::remove(s.begin(),s.end(),L'-'),s.end()); return s.substr(1,24);
}
static std::string utf8(const Text& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);
    std::string out(n,0); WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),out.data(),n,nullptr,nullptr); return out;
}
static Text errorMessage() {
    try {throw;}
    catch(const Error& e){return e.message;}
    catch(const fs::filesystem_error& e){return L"文件操作失败 "+e.path1().wstring()+L" ("+std::to_wstring(e.code().value())+L")";}
    catch(...){return L"系统操作失败";}
}
void commit(const Model& root,const Queue& q,const fs::path& backups) {
    if(q.empty()) return;
    BatchLock lock; WorkingDirectory cwd;
    verifyIdentity(root);
    Graph g=dependencies(); std::set<ProMdl> moving;
    for(const auto& row:q) moving.insert(row.source.handle);
    std::set<std::pair<ProMdlfileType,Text>> targets;
    std::vector<Model> save;
    for(const auto& row:q) {
        auto& m=row.source; verifyIdentity(m); writable(m);
        std::set<ProMdl> seen;
        if(m.handle==root.handle || !contains(g,root.handle,m.handle,seen))
            throw Error{m.filename()+L" 已不在当前装配中。"};
        ProMdl generic=nullptr; ProFamtable table{};
        if(ProFaminstanceGenericGet(m.handle,1,&generic)==PRO_TK_NO_ERROR ||
           (ProFamtableInit(m.handle,&table)==0 && ProFamtableCheck(&table)==0))
            throw Error{L"族表模型须在 Creo 族表中处理："+m.filename()};
        if(!targets.emplace(m.type,row.target).second) throw Error{L"两个模型使用了相同的目标名称："+row.target};
        auto holder=loaded(row.target,m.type);
        if(holder && !moving.count(holder)) throw Error{L"会话中已有模型："+row.target};
        if(!versions(m,row.target).empty() && (!holder || !fs::equivalent(describe(holder).dir,m.dir)))
            throw Error{L"磁盘上已有其他文件："+row.target};
        save.push_back(m);
    }
    for(const auto& [parent,children]:g) {
        if(moving.count(parent)) continue;
        for(auto child:moving) {
            std::set<ProMdl> seen;
            if(contains(g,parent,child,seen)) {auto m=describe(parent); writable(m); save.push_back(m); break;}
        }
    }
    fs::path backup=backups/uniqueId();
    fs::create_directories(backup);
    std::ofstream log(backup/L"journal.tsv",std::ios::binary);
    log.exceptions(std::ios::badbit|std::ios::failbit);
    log<<"\xEF\xBB\xBF"; auto record=[&](Text s){log<<utf8(s)<<"\r\n";log.flush();};
    for(size_t i=0;i<save.size();++i) {
        auto sub=backup/std::to_wstring(i); fs::create_directory(sub);
        auto& m=save[i]; record(L"BACKUP\t"+std::to_wstring(i)+L"\t"+m.dir.wstring()+L"\t"+m.filename());
        for(auto& f:versions(m,m.name)) fs::copy_file(f,sub/f.filename());
    }
    struct Move {const Model* model; Text from,to;};
    std::vector<Move> steps,done;
    std::vector<Text> interim;
    for(auto& row:q) {
        Text tmp;
        do { tmp=L"RN_"+uniqueId(); } while(loaded(tmp,row.source.type) || !versions(row.source,tmp).empty() || targets.count({row.source.type,tmp}));
        interim.push_back(tmp); steps.push_back({&row.source,row.source.name,tmp});
    }
    for(size_t i=0;i<q.size();++i) steps.push_back({&q[i].source,interim[i],q[i].target});
    done.reserve(steps.size());
    bool saving=false;
    try {
        for(const auto& step:steps) {
            record(L"RENAME\t"+step.from+L"\t"+step.to);
            moveModel(*step.model,step.to);
            done.push_back(step);
            if(versions(*step.model,step.to).empty() || !versions(*step.model,step.from).empty())
                throw Error{L"Creo 磁盘改名核对失败："+step.from+L" → "+step.to};
        }
        saving=true;
        for(const auto& m:save) {
            ProPath dir{}; wcscpy_s(dir,m.dir.c_str()); check(ProDirectoryChange(dir),L"切换保存目录");
            check(ProMdlSave(m.handle),L"保存 "+m.filename());
        }
        record(L"COMMITTED");
    } catch(...) {
        Text why=errorMessage(); bool restored=true;
        for(auto it=done.rbegin();it!=done.rend();++it) {
            try { moveModel(*it->model,it->from); } catch(...){ restored=false; break; }
        }
        if(restored && saving) for(auto& m:save) {
            ProPath dir{}; wcscpy_s(dir,m.dir.c_str());
            if(ProDirectoryChange(dir)!=0 || ProMdlSave(m.handle)!=0) restored=false;
        }
        for(auto& row:q) if(loaded(row.source.name,row.source.type)!=row.source.handle || versions(row.source,row.source.name).empty()) restored=false;
        throw Error{why+(restored?L"\n已恢复原名。":L"\n未能完整回退，请保留当前会话并根据备份核对。")+L"\n备份："+backup.wstring()};
    }
    ProTreetoolRefresh(root.handle);
}
}
