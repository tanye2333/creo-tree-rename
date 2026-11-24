#include "rename.hpp"
#define NOMINMAX
#include <windows.h>
#include <ProArray.h>
#include <ProAsmcomp.h>
#include <ProAsmcomppath.h>
#include <ProFeature.h>
#include <ProFeatType.h>
#include <ProSelbuffer.h>
#include <ProUICmd.h>
#include <ProUIDialog.h>
#include <ProUILabel.h>
#include <ProUIPushbutton.h>
#include <ProUITable.h>
#include <ProUIInputpanel.h>
#include <ProUtil.h>
#include <algorithm>
#include <map>
#include <optional>

using namespace rename_tool;
namespace {

fs::path backupDir;
struct Draft {Model root; Queue queue;};
std::map<Text,Draft> drafts;
Text identity(const Model& m){return normalize((m.dir/m.filename()).wstring());}
Model currentAssembly() {
    ProMdl h=nullptr; check(ProMdlCurrentGet(&h),L"读取当前装配"); auto m=describe(h);
    if(m.type!=PRO_MDLFILE_ASSEMBLY) throw Error{L"请切换到装配窗口。"};
    return m;
}
std::optional<Model> selection(const Model& root) {
    ProSelection* arr=nullptr;
    if(ProSelbufferSelectionsGet(&arr)!=0) return {};
    struct Owner { ProSelection** p; ~Owner(){ProSelectionarrayFree(*p);} } owner{&arr};
    int n=0; check(ProArraySizeGet((ProArray)arr,&n),L"读取选中项");
    if(n!=1) return {};
    ProModelitem item{}; ProMdl h=nullptr; ProAsmcomppath path{};
    check(ProSelectionModelitemGet(arr[0],&item),L"读取模型树选中项");
    if(item.type==PRO_FEATURE) {
        ProFeattype kind;
        if(ProFeatureTypeGet(&item,&kind)!=0 || kind!=PRO_FEAT_COMPONENT || ProAsmcompMdlGet(&item,&h)!=0) return {};
    } else if(item.type==PRO_PART || item.type==PRO_ASSEMBLY) {
        if(ProSelectionAsmcomppathGet(arr[0],&path)!=0 || path.table_num<1 || ProAsmcomppathMdlGet(&path,&h)!=0) return {};
    }
    if(!h || h==root.handle) return {};
    return describe(h);
}
void report(HWND parent,const Text& msg) {MessageBoxW(parent,msg.c_str(),L"装配文件重命名",MB_OK|MB_ICONWARNING);}
Text exceptionText() {
    try {throw;} catch(const Error& e){return e.message;}
    catch(const fs::filesystem_error& e){return L"文件操作失败："+e.path1().wstring()+L" ("+std::to_wstring(e.code().value())+L")";}
    catch(...){return L"操作未完成，请核对当前装配与暂存清单。";}
}
struct Dialog { Draft& draft; std::optional<Model> model; };

void updateEditor(char* w, Dialog& d) {
    Text value, extension, original = L"请在模型树中选中一个零件或子装配";
    if (d.model) {
        original = d.model->filename();
        extension = L"." + d.model->ext;
        value = d.model->name;
        for (const auto& row : d.draft.queue)
            if (row.source.handle == d.model->handle) value = row.target;
    }
    check(ProUILabelTextSet(w,"original",original.data()),L"显示当前模型");
    check(ProUILabelTextSet(w,"extension",extension.data()),L"显示文件类型");
    check(ProUIInputpanelValueSet(w,"newName",value.data()),L"显示新文件名");
    if (d.model) {
        ProUIInputpanelEnable(w,"newName");
        ProUIPushbuttonEnable(w,"stage");
        ProUIDialogFocusSet(w,"newName");
    } else {
        ProUIInputpanelDisable(w,"newName");
        ProUIPushbuttonDisable(w,"stage");
    }
    if (d.model || !d.draft.queue.empty()) ProUIPushbuttonEnable(w,"save");
    else ProUIPushbuttonDisable(w,"save");
}

void updateTable(char* w, const Queue& queue) {
    Text title=L"待重命名文件（"+std::to_wstring(queue.size())+L"）";
    check(ProUILabelTextSet(w,"queueLabel",title.data()),L"显示暂存数量");
    std::vector<std::string> names;
    for (size_t i=0; i<queue.size(); ++i) names.push_back(std::to_string(i+1));
    std::vector<char*> rows;
    for (auto& name : names) rows.push_back(name.data());
    check(ProUITableRownamesSet(w,"queue",static_cast<int>(rows.size()),rows.data()),L"刷新暂存表格");
    for (size_t i=0; i<queue.size(); ++i) {
        const auto& e=queue[i];
        Text label=std::to_wstring(i+1), source=e.source.filename(), target=e.target+L"."+e.source.ext;
        check(ProUITableRowLabelSet(w,"queue",rows[i],label.data()),L"显示行号");
        check(ProUITableCellLabelSet(w,"queue",rows[i],"source",source.data()),L"显示原文件名");
        check(ProUITableCellLabelSet(w,"queue",rows[i],"target",target.data()),L"显示暂存文件名");
    }
    ProUIPushbuttonDisable(w,"undo");
}

std::optional<size_t> selectedRow(char* w, size_t count) {
    int n=0; char** cells=nullptr;
    if (ProUITableSelectednamesGet(w,"queue",&n,&cells)!=PRO_TK_NO_ERROR) return {};
    const int row=(n>=2 && cells && cells[0]) ? atoi(cells[0]) : 0;
    if (cells) ProStringarrayFree(cells,n);
    if (row<1 || static_cast<size_t>(row)>count) return {};
    return static_cast<size_t>(row-1);
}

void onSelection(char* w,char*,ProAppData data) {
    auto& d=*static_cast<Dialog*>(data);
    if (selectedRow(w,d.draft.queue.size())) ProUIPushbuttonEnable(w,"undo");
    else ProUIPushbuttonDisable(w,"undo");
}

void onRow(char* w,char* component,ProAppData data) {
    try {
        auto& d=*static_cast<Dialog*>(data);
        auto& queue=d.draft.queue;
        auto row=selectedRow(w,queue.size());
        if (!row) return;
        if (strcmp(component,"undo")==0) {
            if (d.model && d.model->handle==queue[*row].source.handle) d.model.reset();
            queue.erase(queue.begin()+*row);
            updateTable(w,queue);
        } else d.model=queue[*row].source;
        updateEditor(w,d);
    } catch (...) {report(GetActiveWindow(),exceptionText());}
}

void finish(char* w,char* component,ProAppData data) {
    try {
        auto& d=*static_cast<Dialog*>(data);
        if (d.model) {
            wchar_t* raw=nullptr;
            check(ProUIInputpanelValueGet(w,"newName",&raw),L"读取新文件名");
            Text value=raw ? raw : L"";
            if (raw) ProWstringFree(raw);
            stage(d.draft.queue,*d.model,value);
        }
        if (strcmp(component,"save")==0 && !d.draft.queue.empty()) {
            updateTable(w,d.draft.queue);
            commit(d.draft.root,d.draft.queue,backupDir);
            d.draft.queue.clear();
        }
        ProUIDialogExit(w,0);
    } catch (...) {report(GetActiveWindow(),exceptionText());}
}

void closeDialog(char* w,char*,ProAppData) { ProUIDialogExit(w,0); }

void showDialog(Dialog& d) {
    char w[]="tr_file_rename";
    check(ProUIDialogCreate(w,w),L"载入 Creo 重命名窗口");
    struct Cleanup { char* w; ~Cleanup(){ ProUIDialogDestroy(w); } } cleanup{w};
    check(ProUIDialogTitleSet(w,L"装配文件重命名"),L"设置对话框标题");
    ProUILabelTextSet(w,"originalLabel",L"当前文件");
    ProUILabelTextSet(w,"nameLabel",L"新名称");
    ProUIPushbuttonTextSet(w,"undo",L"撤回所选");
    ProUIPushbuttonTextSet(w,"stage",L"暂存");
    ProUIPushbuttonTextSet(w,"save",L"应用并保存");
    ProUIPushbuttonTextSet(w,"close",L"关闭");
    ProUITableColumnLabelSet(w,"queue","source",L"当前文件名");
    ProUITableColumnLabelSet(w,"queue","target",L"新文件名");
    check(ProUITableSelectionpolicySet(w,"queue",PROUISELPOLICY_SINGLE),L"设置单选表格");
    check(ProUIInputpanelAutohighlightEnable(w,"newName"),L"设置名称输入框");
    check(ProUIDialogCloseActionSet(w,closeDialog,&d),L"设置关闭操作");
    check(ProUIPushbuttonActivateActionSet(w,"close",closeDialog,&d),L"设置关闭按钮");
    check(ProUIPushbuttonActivateActionSet(w,"undo",onRow,&d),L"设置撤回按钮");
    check(ProUITableSelectActionSet(w,"queue",onSelection,&d),L"设置表格选择");
    check(ProUITableActivateActionSet(w,"queue",onRow,&d),L"设置表格编辑");
    check(ProUIInputpanelActivateActionSet(w,"newName",finish,&d),L"设置回车暂存");
    for (auto button : {"stage","save"})
        check(ProUIPushbuttonActivateActionSet(w,const_cast<char*>(button),finish,&d),L"设置提交按钮");
    updateTable(w,d.draft.queue);
    updateEditor(w,d);
    int status=0;
    check(ProUIDialogActivate(w,&status),L"显示 Creo 重命名窗口");
}
int edit(uiCmdCmdId,uiCmdValue*,void*) {
    try {
        auto root=currentAssembly(); auto key=identity(root);
        auto it=drafts.try_emplace(key,Draft{root,{}}).first;
        if(it->second.root.handle!=root.handle) it->second=Draft{root,{}};
        Dialog d{it->second,selection(root)};
        showDialog(d);
    } catch(...){report(GetActiveWindow(),exceptionText());}
    return 0;
}
int saveBracket(uiCmdCmdId,uiCmdValue*,int entering,void**) {
    if(!entering || drafts.empty()) return 1;
    try {
        ProMdl h=nullptr; if(ProMdlCurrentGet(&h)!=0) return 1;
        for(auto& item:drafts) {
            auto& d=item.second;
            if(d.root.handle!=h || d.queue.empty()) continue;
            if(identity(describe(h))!=item.first) continue;
            commit(d.root,d.queue,backupDir); d.queue.clear();
            return 0; // The commit has already saved the root and referencing assemblies.
        }
    } catch(...){report(GetActiveWindow(),exceptionText());return 0;}
    return 1;
}
uiCmdAccessState access(uiCmdAccessMode) {return ACCESS_AVAILABLE;}
}
extern "C" int user_initialize(int,char**,char*,char*,wchar_t err[80]) {
    try {
        check(ProUITranslationFilesEnable(),L"注册 Creo 界面资源");
        HMODULE m;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              (LPCWSTR)&user_initialize,&m)) return -1;
        wchar_t p[32768]; GetModuleFileNameW(m,p,32768);
        backupDir=fs::path(p).parent_path().parent_path()/L"backups";
        uiCmdCmdId cmd{},save{};
        check(ProCmdActionAdd((char*)"TreeFileRename",edit,uiProeImmediate,access,PRO_B_FALSE,PRO_B_FALSE,&cmd),L"注册改名命令");
        ProFileName messages=L"tree_rename.txt";
        check(ProCmdDesignate(cmd,(char*)"TR_Label",(char*)"TR_Help",(char*)"TR_Description",messages),L"注册按钮");
        check(ProCmdCmdIdFind((char*)"ProCmdModelSave",&save),L"获取保存命令");
        static void* data=nullptr;
        check(ProCmdBracketFuncAdd(save,saveBracket,(char*)"TreeFileRenameSave",&data),L"连接保存命令");
        return 0;
    } catch(...){wcsncpy_s(err,80,exceptionText().c_str(),_TRUNCATE);return -1;}
}
extern "C" void user_terminate(){ drafts.clear(); }


