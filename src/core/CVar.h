#pragma once
#include <string>
#include <unordered_map>
#include <functional>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include "core/Logger.h"

namespace CVarPrefix {
    inline const std::vector<std::string>& All() {
        static const std::vector<std::string> v = {
            "sys", "rnd", "env", "gam", "gmd", "edt",
            "phs", "snd", "ai", "net",
            "chr", "con", "inp", "veh", "hud", "res", "dbg", "scr"
        };
        return v;
    }

    inline std::string ToLowerCopy(const std::string& s) {
        std::string r = s;
        std::transform(r.begin(), r.end(), r.begin(),
            [](unsigned char c) { return (char)std::tolower(c); });
        return r;
    }

    inline std::string Extract(const std::string& name) {
        std::string low = ToLowerCopy(name);
        for (const auto& p : All()) {
            if (low.size() > p.size() + 1 &&
                low.compare(0, p.size(), p) == 0 &&
                low[p.size()] == '_') {
                return p;
            }
        }
        return "";
    }

    inline bool IsValid(const std::string& name) {
        return !Extract(name).empty();
    }
}

enum class CVarType { Bool, Int, Float, String };

class CVar {
public:
    std::string Name;
    std::string Description;
    CVarType    Type = CVarType::Float;

    bool        bValue = false;
    int         iValue = 0;
    float       fValue = 0.0f;
    std::string sValue;

    float MinVal = 0.0f;
    float MaxVal = 0.0f;

    std::function<void()> OnChanged;

    std::string GetValueString() const {
        char buf[64];
        switch (Type) {
        case CVarType::Bool:   return bValue ? "1" : "0";
        case CVarType::Int:    snprintf(buf, sizeof(buf), "%d", iValue); return buf;
        case CVarType::Float:  snprintf(buf, sizeof(buf), "%.4f", fValue); return buf;
        case CVarType::String: return sValue;
        }
        return "";
    }

    bool SetFromString(const std::string& s) {
        switch (Type) {
        case CVarType::Bool: {
            bool v = (s == "1" || s == "true" || s == "on" || s == "yes");
            if (bValue != v) { bValue = v; if (OnChanged) OnChanged(); }
            return true;
        }
        case CVarType::Int: {
            int v = atoi(s.c_str());
            if (v < (int)MinVal) v = (int)MinVal;
            if (v > (int)MaxVal) v = (int)MaxVal;
            if (iValue != v) { iValue = v; if (OnChanged) OnChanged(); }
            return true;
        }
        case CVarType::Float: {
            float v = (float)atof(s.c_str());
            if (v < MinVal) v = MinVal;
            if (v > MaxVal) v = MaxVal;
            if (fValue != v) { fValue = v; if (OnChanged) OnChanged(); }
            return true;
        }
        case CVarType::String: {
            if (sValue != s) { sValue = s; if (OnChanged) OnChanged(); }
            return true;
        }
        }
        return false;
    }
};

class CVarRegistry {
public:
    static CVarRegistry& Get() { static CVarRegistry inst; return inst; }

    CVar* RegisterBool(const std::string& name, const std::string& desc, bool def,
        std::function<void()> onChanged = nullptr) {
        CVar* c = new CVar();
        c->Name = name; c->Description = desc; c->Type = CVarType::Bool;
        c->bValue = def; c->OnChanged = std::move(onChanged);
        return RegisterOrReject(c);
    }
    CVar* RegisterInt(const std::string& name, const std::string& desc, int def, int minV, int maxV,
        std::function<void()> onChanged = nullptr) {
        CVar* c = new CVar();
        c->Name = name; c->Description = desc; c->Type = CVarType::Int;
        c->iValue = def; c->MinVal = (float)minV; c->MaxVal = (float)maxV;
        c->OnChanged = std::move(onChanged);
        return RegisterOrReject(c);
    }
    CVar* RegisterFloat(const std::string& name, const std::string& desc, float def, float minV, float maxV,
        std::function<void()> onChanged = nullptr) {
        CVar* c = new CVar();
        c->Name = name; c->Description = desc; c->Type = CVarType::Float;
        c->fValue = def; c->MinVal = minV; c->MaxVal = maxV;
        c->OnChanged = std::move(onChanged);
        return RegisterOrReject(c);
    }
    CVar* RegisterString(const std::string& name, const std::string& desc, const std::string& def,
        std::function<void()> onChanged = nullptr) {
        CVar* c = new CVar();
        c->Name = name; c->Description = desc; c->Type = CVarType::String;
        c->sValue = def; c->OnChanged = std::move(onChanged);
        return RegisterOrReject(c);
    }

    CVar* Find(const std::string& name) const {
        auto it = m_Map.find(CVarPrefix::ToLowerCopy(name));
        return (it != m_Map.end()) ? it->second : nullptr;
    }

    const std::vector<CVar*>& GetAll() const { return m_CVars; }
    const std::vector<std::string>& GetPrefixWarnings() const { return m_PrefixWarnings; }

private:
    std::vector<CVar*> m_CVars;
    std::unordered_map<std::string, CVar*> m_Map;
    std::vector<std::string> m_PrefixWarnings;

    CVar* RegisterOrReject(CVar* c) {
        if (!CVarPrefix::IsValid(c->Name)) {
            std::string msg =
                "CVar '" + c->Name + "' rejected: prefix must be one of "
                "sys|rnd|env|gam|gmd|edt|phs|snd|ai|net|chr|con|inp|veh|hud|res|dbg|scr followed by '_'";
            m_PrefixWarnings.push_back(msg);
            FROS_LOG_WARN("[CVAR] %s", msg.c_str());
            delete c;
            return nullptr;
        }
        std::string key = CVarPrefix::ToLowerCopy(c->Name);
        if (m_Map.count(key)) {
            FROS_LOG_WARN("[CVAR] Duplicate registration ignored: '%s'", c->Name.c_str());
            delete c;
            return nullptr;
        }
        m_CVars.push_back(c);
        m_Map[key] = c;
        return c;
    }
};

#define FROS_CVAR_BOOL(name, desc, def, cb)              CVarRegistry::Get().RegisterBool(name, desc, def, cb)
#define FROS_CVAR_INT(name, desc, def, minv, maxv, cb)   CVarRegistry::Get().RegisterInt(name, desc, def, minv, maxv, cb)
#define FROS_CVAR_FLOAT(name, desc, def, minv, maxv, cb) CVarRegistry::Get().RegisterFloat(name, desc, def, minv, maxv, cb)
#define FROS_CVAR_STRING(name, desc, def, cb)            CVarRegistry::Get().RegisterString(name, desc, def, cb)