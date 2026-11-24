#include "../src/rename.hpp"
#include <ProToolkitDll.h>
#include <ProAsmcomp.h>
#include <ProFeatType.h>
#include <ProFeature.h>
#include <ProSolid.h>
#include <map>
#include <iostream>
#include <io.h>
#include <fcntl.h>
using namespace rename_tool;
using Tree=std::map<int,Text>;
ProError feature(ProFeature* f,ProError,ProAppData data) {
    ProFeattype t; if(ProFeatureTypeGet(f,&t)!=0 || t!=PRO_FEAT_COMPONENT) return PRO_TK_NO_ERROR;
    ProMdl h=nullptr; if(ProAsmcompMdlGet(f,&h)!=0) return PRO_TK_GENERAL_ERROR;
    ProMdlName n{}; if(ProMdlMdlnameGet(h,n)!=0) return PRO_TK_GENERAL_ERROR;
    (*(Tree*)data)[f->id]=normalize(n); return PRO_TK_NO_ERROR;
}
void require(bool value,const Text& why){if(!value) throw Error{why};}
void start(){
    char launch[]="\"D:\\Program Files\\PTC\\Creo 12.4.0.0\\Parametric\\bin\\parametric.exe\" -g:no_graphics -i:rpc_input";
    check(ProEngineerStart(launch,(char*)""),L"start");
}
Model retrieve(){
    ProMdl h; ProMdlName name=L"vrt008a-kj";check(ProMdlnameRetrieve(name,PRO_MDLFILE_ASSEMBLY,&h),L"retrieve");
    return describe(h);
}
Model part(const wchar_t* name) {
    ProMdlName n; wcscpy_s(n,name);ProMdl h=nullptr;
    check(ProMdlnameInit(n,PRO_MDLFILE_PART,&h),L"lookup");return describe(h);
}
int main(int argc,char** argv){
    if(argc!=2 || !fs::exists("isolated-test.marker")) return 2;
    _setmode(_fileno(stdout), _O_U8TEXT); _setmode(_fileno(stderr), _O_U8TEXT); std::wcout<<std::unitbuf;
    bool running=false;
    try {
        start();running=true;auto root=retrieve();
        require(fs::equivalent(root.dir,fs::current_path()),L"wrong root");
        Tree before;check(ProSolidFeatVisit((ProSolid)root.handle,feature,nullptr,&before),L"read tree");
        auto a=part(L"vrt008a-01-01"),b=part(L"vrt008a-01-05"),c=part(L"vrt008a-01-03");
        for(auto m:{a,b,c}) require(fs::equivalent(m.dir,root.dir),L"non-test member");
        Queue q;stage(q,a,b.name);stage(q,a,b.name);require(q.size()==1,L"duplicate");
        stage(q,a,a.name);require(q.empty(),L"cancel");
        stage(q,a,b.name);
        try {commit(root,q,root.dir/"backups");throw 1;}catch(const Error& e){std::wcout<<L"occupied rejected: "<<e.message<<L"\n";}
        stage(q,b,a.name);stage(q,c,L"rn_test_final");
        commit(root,q,root.dir/"backups"); std::wcout<<L"swap and rename committed\n";
        ProEngineerEnd();running=false;start();running=true;root=retrieve();
        Tree after;check(ProSolidFeatVisit((ProSolid)root.handle,feature,nullptr,&after),L"reopen tree");
        for(auto& [id,n]:before) {
            Text want=n==a.name?b.name:n==b.name?a.name:n==c.name?L"RN_TEST_FINAL":n;
            require(after.at(id)==want,L"wrong placement id "+std::to_wstring(id));
        }
        require(after.size()==before.size(),L"placement count");
        std::wcout<<L"PASS reopened "<<after.size()<<L" placements\n"; ProEngineerEnd();return 0;
    } catch(const Error& e){std::wcerr<<L"ERROR "<<e.message<<L"\n";}
      catch(...){std::wcerr<<L"unexpected test error\n";}
    if(running)ProEngineerEnd();return 1;
}

