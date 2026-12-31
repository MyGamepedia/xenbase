#pragma semicolon 1
#pragma newdecls required
#pragma dynamic 2097152
#define XB_ACHIEVEMENTS_PROVIDER
#include <xenbase_achievements>

#define XB_MAX_FILE 1048576
#define XB_MAX_STRING 16384

public Plugin myinfo =
{
    name = "Xenbase Achievements",
    author = "Xenbase",
    description = "Shared achievement manager for the local QtUI profile",
    version = "1.1"
};

enum Operation
{
    Op_GiveAchievement,
    Op_IsValidAchievement,
    Op_IsAchievementUnlocked,
    Op_CheckAchievement,
    Op_GetAchievementCount,
    Op_GetAchievementGoal,
    Op_IncrementAchievement,
    Op_DecrementAchievement,
    Op_GetAchievementBool,
    Op_GetAchievementInt,
    Op_GetAchievementFloat,
    Op_GetAchievementString,
    Op_SetAchievementBool,
    Op_SetAchievementInt,
    Op_SetAchievementFloat,
    Op_SetAchievementString
};

enum struct Achievement
{
    int obj;
    char name[256];
    int count;
    int goal;
    bool unlocked;
    bool special;

    bool Load(const char[] text, const char[] name)
    {
        bool hidden;
        return AchievementFind(text, name, this.obj)
            && AchievementGetString(text, this.obj, "name", this.name, sizeof(this.name))
            && AchievementGetBool(text, this.obj, "hidden", hidden)
            && AchievementGetBool(text, this.obj, "unlocked", this.unlocked)
            && AchievementGetInt(text, this.obj, "goal", this.goal) && this.goal >= 0
            && AchievementProgress(text, this.obj, this.count, this.special);
    }

    bool Unlock(char[] text, int capacity)
    {
        if (this.unlocked) return false;
        if (!this.special && this.count != this.goal)
        {
            if (!AchievementSetInt(text, capacity, this.obj, "count", this.goal)) return false;
            this.count = this.goal;
        }
        this.unlocked = AchievementSetBool(text, capacity, this.obj, "unlocked", true);
        return this.unlocked;
    }

    bool ChangeCount(char[] text, int capacity, int amount, bool increase)
    {
        if (this.special || this.unlocked || amount <= 0) return false;
        int next;
        if (increase)
            next = amount >= this.goal-this.count ? this.goal : this.count+amount;
        else
            next = amount >= this.count ? 0 : this.count-amount;
        if (next == this.count || !AchievementSetInt(text, capacity, this.obj, "count", next)) return false;
        this.count = next;
        return !increase || next < this.goal || this.Unlock(text, capacity);
    }

    bool Edit(char[] text, int capacity, Operation op, const char[] key, any value, const char[] str)
    {
        if (this.unlocked) return false;
        switch (op)
        {
            case Op_GiveAchievement: return this.Unlock(text, capacity);
            case Op_CheckAchievement: return this.count >= this.goal && this.Unlock(text, capacity);
            case Op_IncrementAchievement, Op_DecrementAchievement:
                return this.ChangeCount(text, capacity, value, op == Op_IncrementAchievement);
        }

        if (!key[0] || StrEqual(key,"name") || StrEqual(key,"goal") || StrEqual(key,"count")
                || StrEqual(key,"hidden") || StrEqual(key,"unlocked") || StrEqual(key,"icon")) return false;
        bool ok;
        switch (op)
        {
            case Op_SetAchievementBool: ok = AchievementSetBool(text, capacity, this.obj, key, value);
            case Op_SetAchievementInt: ok = AchievementSetInt(text, capacity, this.obj, key, value);
            case Op_SetAchievementFloat: ok = AchievementSetFloat(text, capacity, this.obj, key, view_as<float>(value));
            case Op_SetAchievementString: ok = AchievementSetString(text, capacity, this.obj, key, str);
        }
        if (!ok) return false;
        if (!AJMatch(key, 0, "goal_special_")) return true;
        if (!AchievementProgress(text, this.obj, this.count, this.special)) return false;
        return !this.special || this.count < this.goal || this.Unlock(text, capacity);
    }
}

enum struct CXenbaseAchievementManager
{
    ConVar cheats;
    ConVar commentary;
    bool hadCheats;
    bool historyKnown;
    char path[PLATFORM_MAX_PATH];
    GlobalForward onUnlock;
    GlobalForward onProgress;

    void Init()
    {
        BuildPath(Path_SM, this.path, sizeof(this.path), "../../achievements/achievements.json");
        this.cheats = FindConVar("sv_cheats");
        this.commentary = FindConVar("commentary");
        if (this.cheats == null || this.commentary == null)
        {
            SetFailState("Missing sv_cheats or commentary");
            return;
        }
        this.hadCheats = this.cheats.BoolValue;
        this.cheats.AddChangeHook(OnCheatsChanged);
        this.onUnlock = new GlobalForward("XbAchievementManager_OnAchievementUnlocked", ET_Ignore, Param_String);
        this.onProgress = new GlobalForward("XbAchievementManager_OnAchievementProgress", ET_Ignore, Param_String, Param_Cell, Param_Cell);
    }

    void MapInit()
    {
        this.hadCheats = this.cheats.BoolValue;
        this.historyKnown = true;
    }

    bool HadCheatsOn()
    {
        return this.hadCheats;
    }

    bool IsInCommentaryMode()
    {
        return this.commentary.BoolValue;
    }

    bool CanEarnAchievements()
    {
        return this.historyKnown && !this.hadCheats && !this.cheats.BoolValue && !this.IsInCommentaryMode();
    }

    bool Read(char[] text, int capacity, int length)
    {
        File file = OpenFile(this.path, "rb");
        if (file == null) return false;
        int bytes = file.ReadString(text, capacity, length);
        delete file;
        text[length] = 0;
        return bytes == length && strlen(text) == length;
    }

    bool Save(const char[] text)
    {
        int root;
        if (strlen(text) > XB_MAX_FILE || !AJValidate(text, root)) return false;
        char temp[PLATFORM_MAX_PATH], backup[PLATFORM_MAX_PATH];
        Format(temp, sizeof(temp), "%s.xb.tmp", this.path);
        Format(backup, sizeof(backup), "%s.xb.bak", this.path);
        if (FileExists(backup))
        {
            LogError("Previous backup needs recovery: %s", backup);
            return false;
        }
        File file = OpenFile(temp, "wb");
        if (file == null) return false;
        bool ok = file.WriteString(text, false) && file.Flush();
        delete file;
        if (!ok || FileSize(temp) != strlen(text) || !RenameFile(backup, this.path))
        {
            DeleteFile(temp);
            return false;
        }
        if (!RenameFile(this.path, temp))
        {
            if (!RenameFile(this.path, backup)) LogError("Restore achievements from %s", backup);
            DeleteFile(temp);
            return false;
        }
        if (!DeleteFile(backup)) LogError("Could not remove %s", backup);
        return true;
    }

    bool Apply(Achievement entry, char[] text, int capacity, Operation op,
               const char[] key, any value, const char[] str)
    {
        if (!this.CanEarnAchievements()) return false;
        int previous = entry.count;
        if (!entry.Edit(text, capacity, op, key, value, str)) return false;
        if (!this.Save(text))
        {
            LogError("Failed to save achievement %s", entry.name);
            return false;
        }
        // One console marker per committed edit, even when progress and unlock coincide.
        ExecuteLocalClientCommandUnrestricted("echo ^@#!_cacheachivements");
        this.Notify(entry, previous);
        return true;
    }

    void Notify(Achievement entry, int previous)
    {
        if (previous != entry.count)
        {
            Call_StartForward(this.onProgress);
            Call_PushString(entry.name);
            Call_PushCell(entry.count);
            Call_PushCell(entry.goal);
            Call_Finish();
        }
        if (entry.unlocked)
        {
            Call_StartForward(this.onUnlock);
            Call_PushString(entry.name);
            Call_Finish();
        }
    }
}

CXenbaseAchievementManager g_pXenbaseAchievementManager;

public APLRes AskPluginLoad2(Handle myself, bool late, char[] error, int errMax)
{
    RegPluginLibrary("xenbase_achievements");
    CreateNative("XbAchievementManager_GiveAchievement", Native_GiveAchievement);
    CreateNative("XbAchievementManager_IsValidAchievement", Native_IsValidAchievement);
    CreateNative("XbAchievementManager_IsAchievementUnlocked", Native_IsAchievementUnlocked);
    CreateNative("XbAchievementManager_CheckAchievement", Native_CheckAchievement);
    CreateNative("XbAchievementManager_CanEarnAchievements", Native_CanEarnAchievements);
    CreateNative("XbAchievementManager_HadCheatsOn", Native_HadCheatsOn);
    CreateNative("XbAchievementManager_IsInCommentaryMode", Native_IsInCommentaryMode);
    CreateNative("XbAchievementManager_GetAchievementCount", Native_GetAchievementCount);
    CreateNative("XbAchievementManager_GetAchievementGoal", Native_GetAchievementGoal);
    CreateNative("XbAchievementManager_IncrementAchievement", Native_IncrementAchievement);
    CreateNative("XbAchievementManager_DecrementAchievement", Native_DecrementAchievement);
    CreateNative("XbAchievementManager_GetAchievementBool", Native_GetAchievementBool);
    CreateNative("XbAchievementManager_GetAchievementInt", Native_GetAchievementInt);
    CreateNative("XbAchievementManager_GetAchievementFloat", Native_GetAchievementFloat);
    CreateNative("XbAchievementManager_GetAchievementString", Native_GetAchievementString);
    CreateNative("XbAchievementManager_SetAchievementBool", Native_SetAchievementBool);
    CreateNative("XbAchievementManager_SetAchievementInt", Native_SetAchievementInt);
    CreateNative("XbAchievementManager_SetAchievementFloat", Native_SetAchievementFloat);
    CreateNative("XbAchievementManager_SetAchievementString", Native_SetAchievementString);
    return APLRes_Success;
}

public void OnPluginStart()
{
    g_pXenbaseAchievementManager.Init();
}

// Only the client tracks progress. After a late load, wait for the next
// map so the manager observes the entire sv_cheats history.
public void OnMapInitClient(const char[] mapName)
{
    g_pXenbaseAchievementManager.MapInit();
}

public void OnMapEndClient()
{
    g_pXenbaseAchievementManager.historyKnown = false;
}

public void OnCheatsChanged(ConVar convar, const char[] oldValue, const char[] newValue)
{
    if (convar.BoolValue) g_pXenbaseAchievementManager.hadCheats = true;
}

bool ReadArgument(int param, char[] output, int capacity)
{
    int length;
    return GetNativeStringLength(param, length) == 0 && length < capacity
        && GetNativeString(param, output, capacity) == 0;
}

any Dispatch(Operation op)
{
    bool getScalar = op == Op_GetAchievementBool || op == Op_GetAchievementInt || op == Op_GetAchievementFloat;
    bool getString = op == Op_GetAchievementString;
    bool setter = op == Op_SetAchievementBool || op == Op_SetAchievementInt
        || op == Op_SetAchievementFloat || op == Op_SetAchievementString;
    int failure = (op == Op_GetAchievementGoal || op == Op_GetAchievementCount) ? -1 : 0;
    if (getScalar) SetNativeCellRef(3, 0);
    if (getString)
    {
        if (GetNativeCell(4) <= 0) return false;
        SetNativeString(3, "", 1);
    }
    char name[256], key[512];
    if (!ReadArgument(1, name, sizeof(name)) || !name[0]) return failure;
    if ((setter || getScalar || getString) && !ReadArgument(2, key, sizeof(key))) return false;
    int length = FileSize(g_pXenbaseAchievementManager.path);
    if (length <= 0 || length > XB_MAX_FILE) return failure;
    int size;
    if (op == Op_SetAchievementString && (GetNativeStringLength(3, size) != 0 || size > XB_MAX_STRING)) return false;
    int capacity = length + 128 + 6*size;
    char[] text = new char[capacity];
    Achievement entry;
    if (!g_pXenbaseAchievementManager.Read(text, capacity, length) || !entry.Load(text, name)) return failure;
    switch (op)
    {
        case Op_IsValidAchievement: return true;
        case Op_IsAchievementUnlocked: return entry.unlocked;
        case Op_GetAchievementCount: return entry.count;
        case Op_GetAchievementGoal: return entry.goal;
        case Op_GetAchievementBool:
        {
            bool b;
            if (!AchievementGetBool(text, entry.obj, key, b)) return false;
            SetNativeCellRef(3, b);
            return true;
        }
        case Op_GetAchievementInt:
        {
            int i;
            if (!AchievementGetInt(text, entry.obj, key, i)) return false;
            SetNativeCellRef(3, i);
            return true;
        }
        case Op_GetAchievementFloat:
        {
            float f;
            if (!AchievementGetFloat(text, entry.obj, key, f)) return false;
            SetNativeCellRef(3, f);
            return true;
        }
        case Op_GetAchievementString:
        {
            int limit = GetNativeCell(4);
            if (limit > length+1) limit = length+1;
            char[] result = new char[limit];
            if (!AchievementGetString(text, entry.obj, key, result, limit)) return false;
            return SetNativeString(3, result, limit) == 0;
        }
    }
    any value;
    char[] str = new char[size+1];
    if (op == Op_SetAchievementString)
    {
        if (GetNativeString(3, str, size+1) != 0) return false;
    }
    else if (setter) value = GetNativeCell(3);
    else if (op == Op_IncrementAchievement || op == Op_DecrementAchievement) value = GetNativeCell(2);
    return g_pXenbaseAchievementManager.Apply(entry, text, capacity, op, key, value, str);
}

public any Native_GiveAchievement(Handle plugin, int numParams)
{
    return Dispatch(Op_GiveAchievement);
}

public any Native_IsValidAchievement(Handle plugin, int numParams)
{
    return Dispatch(Op_IsValidAchievement);
}

public any Native_IsAchievementUnlocked(Handle plugin, int numParams)
{
    return Dispatch(Op_IsAchievementUnlocked);
}

public any Native_CheckAchievement(Handle plugin, int numParams)
{
    return Dispatch(Op_CheckAchievement);
}

public any Native_CanEarnAchievements(Handle plugin, int numParams)
{
    return g_pXenbaseAchievementManager.CanEarnAchievements();
}

public any Native_HadCheatsOn(Handle plugin, int numParams)
{
    return g_pXenbaseAchievementManager.HadCheatsOn();
}

public any Native_IsInCommentaryMode(Handle plugin, int numParams)
{
    return g_pXenbaseAchievementManager.IsInCommentaryMode();
}

public any Native_GetAchievementCount(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementCount);
}

public any Native_GetAchievementGoal(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementGoal);
}

public any Native_IncrementAchievement(Handle plugin, int numParams)
{
    return Dispatch(Op_IncrementAchievement);
}

public any Native_DecrementAchievement(Handle plugin, int numParams)
{
    return Dispatch(Op_DecrementAchievement);
}

public any Native_GetAchievementBool(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementBool);
}

public any Native_GetAchievementInt(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementInt);
}

public any Native_GetAchievementFloat(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementFloat);
}

public any Native_GetAchievementString(Handle plugin, int numParams)
{
    return Dispatch(Op_GetAchievementString);
}

public any Native_SetAchievementBool(Handle plugin, int numParams)
{
    return Dispatch(Op_SetAchievementBool);
}

public any Native_SetAchievementInt(Handle plugin, int numParams)
{
    return Dispatch(Op_SetAchievementInt);
}

public any Native_SetAchievementFloat(Handle plugin, int numParams)
{
    return Dispatch(Op_SetAchievementFloat);
}

public any Native_SetAchievementString(Handle plugin, int numParams)
{
    return Dispatch(Op_SetAchievementString);
}
