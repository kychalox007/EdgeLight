#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wbemidl.h>
#include <oleauto.h>
#include <algorithm>
#include <string>
#include <vector>
#include "laptop_brightness.h"

namespace laptop {
namespace {
template<class T> class ComPtr {
    T* value=nullptr;
public:
    ~ComPtr() { if(value) value->Release(); }
    ComPtr()=default;
    ComPtr(const ComPtr&)=delete;
    ComPtr& operator=(const ComPtr&)=delete;
    T* operator->() const { return value; }
    T* get() const { return value; }
    T* detach() { T* result=value; value=nullptr; return result; }
    T** out() { if(value) value->Release(); value=nullptr; return &value; }
};
class Bstr {
    BSTR value;
public:
    explicit Bstr(const wchar_t* text):value(SysAllocString(text)) {}
    ~Bstr() { SysFreeString(value); }
    operator BSTR() const { return value; }
};
class Variant {
public:
    VARIANT value;
    Variant() { VariantInit(&value); }
    ~Variant() { VariantClear(&value); }
};
IWbemServices* services=nullptr;
bool comInitialized=false, comOwned=false, shutdownComplete=false;
struct Original {
    std::wstring path;
    int brightness;
    IWbemCallResult* pending=nullptr;
    bool restoring=false;
};
std::vector<Original> originals;
constexpr long WaitMilliseconds=1500;

bool Number(const VARIANT& value,int& result) {
    switch(value.vt) {
    case VT_UI1: result=value.bVal; return true;
    case VT_I2: result=value.iVal; return true;
    case VT_UI2: result=value.uiVal; return true;
    case VT_I4: result=static_cast<int>(value.lVal); return true;
    case VT_UI4: if(value.ulVal<=100) { result=static_cast<int>(value.ulVal); return true; } return false;
    default: return false;
    }
}
bool PropertyString(IWbemClassObject* object,const wchar_t* name,std::wstring& result) {
    Variant value;
    if(FAILED(object->Get(name,0,&value.value,nullptr,nullptr)) || value.value.vt!=VT_BSTR || !value.value.bstrVal) return false;
    result.assign(value.value.bstrVal,SysStringLen(value.value.bstrVal)); return true;
}
bool Ensure() {
    if(shutdownComplete) return false;
    if(services) return true;
    if(!comInitialized) {
        HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        if(FAILED(hr) && hr!=RPC_E_CHANGED_MODE) return false;
        comInitialized=true; comOwned=SUCCEEDED(hr);
        hr=CoInitializeSecurity(nullptr,-1,nullptr,nullptr,RPC_C_AUTHN_LEVEL_DEFAULT,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE,nullptr);
        if(FAILED(hr) && hr!=RPC_E_TOO_LATE) return false;
    }
    ComPtr<IWbemLocator> locator;
    if(FAILED(CoCreateInstance(CLSID_WbemLocator,nullptr,CLSCTX_INPROC_SERVER,IID_IWbemLocator,reinterpret_cast<void**>(locator.out())))) return false;
    Bstr name(L"ROOT\\WMI");
    if(FAILED(locator->ConnectServer(name,nullptr,nullptr,nullptr,WBEM_FLAG_CONNECT_USE_MAX_WAIT,nullptr,nullptr,&services))) { services=nullptr; return false; }
    if(FAILED(CoSetProxyBlanket(services,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE))) {
        services->Release(); services=nullptr; return false;
    }
    return true;
}
bool Query(const wchar_t* query,IEnumWbemClassObject** result) {
    Bstr language(L"WQL"), text(query);
    return SUCCEEDED(services->ExecQuery(language,text,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,result));
}
// A timed-out WMI request keeps executing in the provider. Keep its result so
// restoration can never overtake a pending boost (or another restore).
bool FinishCall(IWbemCallResult* call,bool& completed) {
    completed=false;
    HRESULT status=E_FAIL;
    HRESULT wait=call->GetCallStatus(WaitMilliseconds,&status);
    if(wait!=WBEM_S_NO_ERROR) return false;
    completed=true;
    if(FAILED(status)) return false;
    ComPtr<IWbemClassObject> output;
    if(FAILED(call->GetResultObject(0,output.out())) || !output.get()) return false;
    Variant returned;
    if(FAILED(output->Get(L"ReturnValue",0,&returned.value,nullptr,nullptr))) return false;
    int code=-1;
    return Number(returned.value,code) && code==0;
}
bool SetBrightness(const std::wstring& path,int brightness,bool& accepted,IWbemCallResult** pending) {
    accepted=false;
    *pending=nullptr;
    ComPtr<IWbemClassObject> cls, signature, input;
    Bstr className(L"WmiMonitorBrightnessMethods");
    if(FAILED(services->GetObject(className,0,nullptr,cls.out(),nullptr))) return false;
    if(FAILED(cls->GetMethod(L"WmiSetBrightness",0,signature.out(),nullptr)) || !signature.get()) return false;
    if(FAILED(signature->SpawnInstance(0,input.out()))) return false;
    Variant timeout, level;
    timeout.value.vt=VT_I4; timeout.value.lVal=0;
    level.value.vt=VT_UI1; level.value.bVal=static_cast<BYTE>(std::clamp(brightness,0,100));
    if(FAILED(input->Put(L"Timeout",0,&timeout.value,0)) || FAILED(input->Put(L"Brightness",0,&level.value,0))) return false;
    ComPtr<IWbemCallResult> call;
    Bstr objectPath(path.c_str()), method(L"WmiSetBrightness");
    if(FAILED(services->ExecMethod(objectPath,method,WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,input.get(),nullptr,call.out()))) return false;
    accepted=true;
    if(!call.get()) return false;
    bool completed=false;
    bool success=FinishCall(call.get(),completed);
    if(!completed) *pending=call.detach();
    else if(!success) accepted=false;
    return success;
}
}

bool IsBoosted() { return !originals.empty(); }

bool EnableBoost(std::wstring& error) {
    error.clear();
    if(IsBoosted()) {
        for(const auto& original:originals) if(original.pending) {
            error=L"Предыдущее изменение яркости ещё не завершено. Дождитесь ответа драйвера или измените яркость вручную.";
            return false;
        }
        return true;
    }
    if(!Ensure()) { error=L"Не удалось подключиться к управлению яркостью Windows. Яркость экрана можно изменить вручную."; return false; }
    struct Monitor { std::wstring instance; int brightness; };
    std::vector<Monitor> monitors;
    ComPtr<IEnumWbemClassObject> brightness;
    if(!Query(L"SELECT InstanceName, CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE",brightness.out())) {
        error=L"Драйвер экрана не поддерживает автоматическую яркость ноутбука. Измените яркость вручную."; return false;
    }
    bool complete=true;
    for(int i=0;i<16;++i) {
        ComPtr<IWbemClassObject> object; ULONG count=0;
        HRESULT hr=brightness->Next(1000,1,object.out(),&count);
        if(hr==WBEM_S_FALSE && count==0) break;
        if(FAILED(hr) || count!=1) { complete=false; break; }
        Monitor item; Variant value;
        if(PropertyString(object.get(),L"InstanceName",item.instance) && SUCCEEDED(object->Get(L"CurrentBrightness",0,&value.value,nullptr,nullptr)) && Number(value.value,item.brightness) && item.brightness>=0 && item.brightness<=100) monitors.push_back(item);
    }
    if(monitors.empty() || !complete) {
        error=L"Встроенный экран с управлением яркостью не найден. На этом компьютере яркость нужно изменить вручную."; return false;
    }
    ComPtr<IEnumWbemClassObject> methods;
    if(!Query(L"SELECT InstanceName, __PATH FROM WmiMonitorBrightnessMethods",methods.out())) {
        error=L"Драйвер не предоставил управление яркостью встроенного экрана."; return false;
    }
    std::vector<Original> candidates;
    for(int i=0;i<16;++i) {
        ComPtr<IWbemClassObject> object; ULONG count=0;
        HRESULT hr=methods->Next(1000,1,object.out(),&count);
        if(hr==WBEM_S_FALSE && count==0) break;
        if(FAILED(hr) || count!=1) { complete=false; break; }
        std::wstring name,path;
        if(!PropertyString(object.get(),L"InstanceName",name) || !PropertyString(object.get(),L"__PATH",path)) continue;
        auto monitor=std::find_if(monitors.begin(),monitors.end(),[&](const Monitor& m) { return m.instance==name; });
        if(monitor!=monitors.end()) candidates.push_back({path,monitor->brightness});
    }
    if(!complete || candidates.empty()) { error=L"Драйвер не предоставил управление яркостью встроенного экрана."; return false; }
    bool success=false, failed=false;
    for(const auto& candidate:candidates) {
        bool accepted=false;
        IWbemCallResult* pending=nullptr;
        bool changed=SetBrightness(candidate.path,std::min(100,candidate.brightness+20),accepted,&pending);
        if(accepted) originals.push_back({candidate.path,candidate.brightness,pending,false});
        success|=changed; failed|=!changed;
    }
    if(!success) { error=L"Не удалось повысить яркость: драйвер экрана не подтвердил изменение. Измените яркость вручную."; return false; }
    if(failed) error=L"Яркость повышена не на всех встроенных экранах. Часть изменений драйвер не подтвердил.";
    return true;
}

bool Restore(std::wstring& error) {
    error.clear();
    if(originals.empty()) return true;
    if(!Ensure()) { error=L"Не удалось восстановить яркость экрана. Верните её вручную в настройках Windows."; return false; }
    std::vector<Original> remaining;
    for(auto original:originals) {
        if(original.pending) {
            bool completed=false;
            bool success=FinishCall(original.pending,completed);
            if(!completed) { remaining.push_back(original); continue; }
            original.pending->Release(); original.pending=nullptr;
            if(original.restoring && success) continue;
            original.restoring=false;
        }
        bool accepted=false;
        IWbemCallResult* pending=nullptr;
        if(!SetBrightness(original.path,original.brightness,accepted,&pending)) {
            original.pending=pending; original.restoring=accepted;
            remaining.push_back(original);
        }
    }
    originals=std::move(remaining);
    if(!originals.empty()) { error=L"Драйвер не подтвердил восстановление яркости. Верните её вручную в настройках Windows."; return false; }
    return true;
}

void Shutdown() {
    if(shutdownComplete) return;
    std::wstring ignored; Restore(ignored);
    for(auto& original:originals) if(original.pending) { original.pending->Release(); original.pending=nullptr; }
    if(services) { services->Release(); services=nullptr; }
    if(comOwned) CoUninitialize();
    comOwned=false; comInitialized=false; shutdownComplete=true;
}
}
