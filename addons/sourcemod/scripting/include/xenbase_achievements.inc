#if defined _xenbase_achievements_included
    #endinput
#endif
#define _xenbase_achievements_included

#include <sourcemod>

#if !defined XB_ACHIEVEMENTS_PROVIDER
public SharedPlugin __pl_xenbase_achievements =
{
    name = "xenbase_achievements",
    file = "xenbase_achievements.smx",
    required = 1
};

// Names are case-insensitive. Give awards directly, Check requires count >= goal.
// Neither can award an achievement twice. All writes respect the same restrictions.
native bool XbAchievementManager_GiveAchievement(const char[] name);
native bool XbAchievementManager_IsValidAchievement(const char[] name);
native bool XbAchievementManager_IsAchievementUnlocked(const char[] name);
native bool XbAchievementManager_CheckAchievement(const char[] name);
// Progress requires a client map observed since OnMapInitClient. Dedicated
// servers can read the definitions but cannot update the profile.
native bool XbAchievementManager_CanEarnAchievements();
native bool XbAchievementManager_HadCheatsOn();
native bool XbAchievementManager_IsInCommentaryMode();

// Count includes special conditions. Both queries return -1 on error.
native int XbAchievementManager_GetAchievementCount(const char[] name);
native int XbAchievementManager_GetAchievementGoal(const char[] name);
// Positive amounts only, bounded to [0, goal]. Only ordinary counters can change.
native bool XbAchievementManager_IncrementAchievement(const char[] name, int amount = 1);
native bool XbAchievementManager_DecrementAchievement(const char[] name, int amount = 1);

// Getters return success separately from the value. Keys are case-sensitive.
native bool XbAchievementManager_GetAchievementBool(const char[] name, const char[] key, bool &value);
native bool XbAchievementManager_GetAchievementInt(const char[] name, const char[] key, int &value);
native bool XbAchievementManager_GetAchievementFloat(const char[] name, const char[] key, float &value);
native bool XbAchievementManager_GetAchievementString(const char[] name, const char[] key, char[] value, int maxlength);

// Edit existing custom fields only. Special conditions trigger a completion check.
native bool XbAchievementManager_SetAchievementBool(const char[] name, const char[] key, bool value);
native bool XbAchievementManager_SetAchievementInt(const char[] name, const char[] key, int value);
native bool XbAchievementManager_SetAchievementFloat(const char[] name, const char[] key, float value);
native bool XbAchievementManager_SetAchievementString(const char[] name, const char[] key, const char[] value);

// Delivered after a successful save, using the original name from JSON.
forward void XbAchievementManager_OnAchievementUnlocked(const char[] name);
forward void XbAchievementManager_OnAchievementProgress(const char[] name, int count, int goal);

#else
// Compiled exclusively into xenbase_achievements.smx.
// Small dependency-free JSON reader/editor. All positions are byte offsets in
// UTF-8. Edits replace only the selected scalar, preserving unrelated data.
enum AJType { AJ_Invalid, AJ_Object, AJ_Array, AJ_String, AJ_Bool, AJ_Int, AJ_Float, AJ_Null };

stock void AJWhite(const char[] text, int &p)
{
    while (text[p] == ' ' || text[p] == '\t' || text[p] == '\r' || text[p] == '\n') p++;
}

stock bool AJMatch(const char[] text, int p, const char[] literal)
{
    for (int i; literal[i]; i++) if (text[p+i] != literal[i]) return false;
    return true;
}

stock bool AJEmit(char[] output, int capacity, int &used, int byte)
{
    if (!capacity) return true; // validation/skip mode
    if (used >= capacity-1) return false;
    output[used++] = byte;
    output[used] = 0;
    return true;
}

stock bool AJHex4(const char[] text, int &p, int &code)
{
    code = 0;
    for (int i; i < 4; i++)
    {
        int c = text[p++], digit;
        if (c >= '0' && c <= '9') digit = c-'0';
        else if (c >= 'a' && c <= 'f') digit = c-'a'+10;
        else if (c >= 'A' && c <= 'F') digit = c-'A'+10;
        else return false;
        code = (code << 4) | digit;
    }
    return true;
}

stock bool AJUtf8(char[] output, int capacity, int &used, int code)
{
    // Embedded U+0000 cannot be represented by a SourcePawn string getter.
    if (capacity && code == 0) return false;
    if (code < 0x80) return AJEmit(output, capacity, used, code);
    if (code < 0x800)
        return AJEmit(output, capacity, used, 0xc0 | (code >> 6))
            && AJEmit(output, capacity, used, 0x80 | (code & 63));
    if (code < 0x10000)
        return AJEmit(output, capacity, used, 0xe0 | (code >> 12))
            && AJEmit(output, capacity, used, 0x80 | ((code >> 6) & 63))
            && AJEmit(output, capacity, used, 0x80 | (code & 63));
    return AJEmit(output, capacity, used, 0xf0 | (code >> 18))
        && AJEmit(output, capacity, used, 0x80 | ((code >> 12) & 63))
        && AJEmit(output, capacity, used, 0x80 | ((code >> 6) & 63))
        && AJEmit(output, capacity, used, 0x80 | (code & 63));
}

stock bool AJReadString(const char[] text, int &p, char[] output, int capacity)
{
    int used;
    if (capacity) output[0] = 0;
    if (text[p++] != '"') return false;
    while (text[p] && text[p] != '"')
    {
        int c = text[p++];
        if (c < 0x20) return false;
        if (c == '\\')
        {
            c = text[p++];
            switch (c)
            {
                case '"', '\\', '/': {}
                case 'b': c = 8;
                case 'f': c = 12;
                case 'n': c = 10;
                case 'r': c = 13;
                case 't': c = 9;
                case 'u':
                {
                    int code;
                    if (!AJHex4(text, p, code)) return false;
                    if (code >= 0xd800 && code <= 0xdbff)
                    {
                        if (!AJMatch(text, p, "\\u")) return false;
                        p += 2;
                        int low;
                        if (!AJHex4(text, p, low) || low < 0xdc00 || low > 0xdfff) return false;
                        code = 0x10000 + ((code-0xd800) << 10) + low-0xdc00;
                    }
                    else if (code >= 0xdc00 && code <= 0xdfff) return false;
                    if (!AJUtf8(output, capacity, used, code)) return false;
                    continue;
                }
                default: return false;
            }
        }
        if (!AJEmit(output, capacity, used, c)) return false;
    }
    if (text[p] != '"') return false;
    p++;
    return true;
}

stock bool AJDigit(int c) { return c >= '0' && c <= '9'; }

stock AJType AJValue(const char[] text, int &p, int depth = 0)
{
    if (depth > 64) return AJ_Invalid;
    AJWhite(text, p);
    char ignored[1];
    if (text[p] == '"') return AJReadString(text, p, ignored, 0) ? AJ_String : AJ_Invalid;
    if (text[p] == '{' || text[p] == '[')
    {
        bool obj = text[p++] == '{';
        int closing = obj ? '}' : ']';
        AJWhite(text, p);
        if (text[p] == closing) { p++; return obj ? AJ_Object : AJ_Array; }
        for (;;)
        {
            if (obj)
            {
                if (!AJReadString(text, p, ignored, 0)) return AJ_Invalid;
                AJWhite(text, p);
                if (text[p++] != ':') return AJ_Invalid;
            }
            if (AJValue(text, p, depth+1) == AJ_Invalid) return AJ_Invalid;
            AJWhite(text, p);
            if (text[p] == closing) { p++; return obj ? AJ_Object : AJ_Array; }
            if (text[p++] != ',') return AJ_Invalid;
            AJWhite(text, p);
        }
    }
    if (AJMatch(text, p, "true")) { p += 4; return AJ_Bool; }
    if (AJMatch(text, p, "false")) { p += 5; return AJ_Bool; }
    if (AJMatch(text, p, "null")) { p += 4; return AJ_Null; }
    if (text[p] == '-') p++;
    if (!AJDigit(text[p])) return AJ_Invalid;
    if (text[p] == '0') p++;
    else while (AJDigit(text[p])) p++;
    AJType type = AJ_Int;
    if (text[p] == '.')
    {
        type = AJ_Float; p++;
        if (!AJDigit(text[p])) return AJ_Invalid;
        while (AJDigit(text[p])) p++;
    }
    if (text[p] == 'e' || text[p] == 'E')
    {
        type = AJ_Float; p++;
        if (text[p] == '+' || text[p] == '-') p++;
        if (!AJDigit(text[p])) return AJ_Invalid;
        while (AJDigit(text[p])) p++;
    }
    return type;
}

stock bool AJValidate(const char[] text, int &root)
{
    root = 0;
    if (text[0] == 0xef && text[1] == 0xbb && text[2] == 0xbf) root = 3;
    AJWhite(text, root);
    int end = root;
    if (AJValue(text, end) != AJ_Object) return false;
    AJWhite(text, end);
    return !text[end];
}

stock bool AJMember(const char[] text, int obj, const char[] field, int &start, int &end, AJType &type)
{
    if (text[obj] != '{') return false;
    int p = obj+1;
    bool found;
    AJWhite(text, p);
    while (text[p] != '}')
    {
        char key[512];
        if (!AJReadString(text, p, key, sizeof(key))) return false;
        AJWhite(text, p);
        if (text[p++] != ':') return false;
        AJWhite(text, p);
        int begin = p;
        AJType valueType = AJValue(text, p);
        if (valueType == AJ_Invalid) return false;
        if (StrEqual(key, field))
        {
            if (found) return false;
            found = true; start = begin; end = p; type = valueType;
        }
        AJWhite(text, p);
        if (text[p] == '}') break;
        if (text[p++] != ',') return false;
        AJWhite(text, p);
    }
    return found;
}

stock bool AchievementFind(const char[] text, const char[] name, int &obj)
{
    int root, start, end;
    AJType type;
    if (!AJValidate(text, root)
        || !AJMember(text, root, "version", start, end, type)
        || type != AJ_Int || end != start+1 || text[start] != '1'
        || !AJMember(text, root, "achievements", start, end, type) || type != AJ_Array) return false;
    int p = start+1;
    bool found;
    AJWhite(text, p);
    while (text[p] != ']')
    {
        int item = p, ns, ne;
        AJType itemType = AJValue(text, p), nt;
        if (itemType != AJ_Object || !AJMember(text, item, "name", ns, ne, nt) || nt != AJ_String) return false;
        char candidate[256];
        if (!AJReadString(text, ns, candidate, sizeof(candidate))) return false;
        if (StrEqual(candidate, name, false))
        {
            if (found) return false;
            found = true; obj = item;
        }
        AJWhite(text, p);
        if (text[p] == ']') break;
        if (text[p++] != ',') return false;
        AJWhite(text, p);
    }
    return found;
}

// Return value reports success. The output argument contains the actual value;
// false/zero/empty string must not be confused with a missing or mistyped field.
stock bool AchievementGetBool(const char[] text, int obj, const char[] parameter, bool &value)
{
    value = false;
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || type != AJ_Bool) return false;
    value = text[start] == 't';
    return true;
}

stock bool AchievementGetInt(const char[] text, int obj, const char[] parameter, int &value)
{
    value = 0;
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || type != AJ_Int) return false;
    return AJParseInt(text, start, end, value);
}

stock bool AJParseInt(const char[] text, int start, int end, int &value)
{
    bool negative = text[start] == '-';
    if (negative) start++;
    int result;
    int limit = negative ? view_as<int>(0x80000000) : -2147483647;
    while (start < end)
    {
        int digit = text[start++]-'0';
        if (result < (limit+digit)/10) return false;
        result = result*10-digit;
    }
    value = negative ? result : -result;
    return true;
}

stock bool AchievementGetFloat(const char[] text, int obj, const char[] parameter, float &value)
{
    value = 0.0;
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || (type != AJ_Int && type != AJ_Float)) return false;
    float parsed = StringToFloat(text[start]);
    float maximum = view_as<float>(0x7f7fffff);
    if (parsed != parsed || parsed > maximum || parsed < -maximum) return false;
    value = parsed;
    return true;
}

stock bool AchievementGetString(const char[] text, int obj, const char[] parameter, char[] value, int capacity)
{
    if (capacity <= 0) return false;
    value[0] = 0;
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || type != AJ_String) return false;
    if (AJReadString(text, start, value, capacity)) return true;
    value[0] = 0;
    return false;
}

stock bool AJReplace(char[] text, int capacity, int start, int end, const char[] literal)
{
    if (strlen(text) - (end-start) + strlen(literal) >= capacity) return false;
    if (end-start == strlen(literal) && strncmp(text[start], literal, end-start) == 0) return true;
    char[] result = new char[capacity];
    int out;
    for (int i; i < start; i++) result[out++] = text[i];
    for (int i; literal[i]; i++) result[out++] = literal[i];
    for (int i = end; text[i]; i++) result[out++] = text[i];
    result[out] = 0;
    strcopy(text, capacity, result);
    return true;
}

stock bool AchievementSetBool(char[] text, int capacity, int obj, const char[] parameter, bool value)
{
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || type != AJ_Bool) return false;
    return AJReplace(text, capacity, start, end, value ? "true" : "false");
}

stock bool AchievementSetInt(char[] text, int capacity, int obj, const char[] parameter, int value)
{
    int start, end; AJType type;
    if (!AJMember(text, obj, parameter, start, end, type) || type != AJ_Int) return false;
    char number[16];
    IntToString(value, number, sizeof(number));
    return AJReplace(text, capacity, start, end, number);
}

stock bool AJIsNumber(AJType type)
{
    return type == AJ_Int || type == AJ_Float;
}

stock bool AchievementSetFloat(char[] text, int capacity, int obj, const char[] key, float value)
{
    int start, end;
    AJType type;
    if (!AJMember(text, obj, key, start, end, type) || !AJIsNumber(type)) return false;
    if ((view_as<int>(value) & 0x7f800000) == 0x7f800000) return false;
    char number[64];
    FloatToString(value, number, sizeof(number));
    // SourceMod's FloatToString uses six decimals. Avoid silently rounding small values.
    if (StringToFloat(number) != value)
    {
        FormatEx(number, sizeof(number), "%.12f", value);
        if (StringToFloat(number) != value) return false;
    }
    return AJReplace(text, capacity, start, end, number);
}

stock bool AchievementSetString(char[] text, int capacity, int obj, const char[] key, const char[] value)
{
    int start, end;
    AJType type;
    if (!AJMember(text, obj, key, start, end, type) || type != AJ_String) return false;
    static const char hex[] = "0123456789abcdef";
    char[] quoted = new char[6*strlen(value)+3];
    int p;
    quoted[p++] = '"';
    for (int i; value[i]; i++)
    {
        int c = value[i];
        if (c < 32)
        {
            quoted[p++] = '\\';
            quoted[p++] = 'u';
            quoted[p++] = '0';
            quoted[p++] = '0';
            quoted[p++] = hex[c >> 4];
            quoted[p++] = hex[c & 15];
        }
        else
        {
            if (c == '"' || c == '\\') quoted[p++] = '\\';
            quoted[p++] = c;
        }
    }
    quoted[p++] = '"';
    quoted[p] = 0;
    return AJReplace(text, capacity, start, end, quoted);
}

// Match achievement-data.js. An eligible but incomplete condition overrides count.
stock bool AchievementProgress(const char[] text, int obj, int &count, bool &special)
{
    int p = obj+1;
    count = 0;
    special = false;
    char key[512], companion[518];
    AJWhite(text, p);
    while (text[p] != '}')
    {
        if (!AJReadString(text, p, key, sizeof(key))) return false;
        AJWhite(text, p);
        if (text[p++] != ':') return false;
        AJWhite(text, p);
        int start = p;
        AJType type = AJValue(text, p);
        if (type == AJ_Invalid) return false;
        int end = p;
        AJWhite(text, p);
        if (text[p] == ',') { p++; AJWhite(text, p); }

        int len = strlen(key);
        if (len <= 13 || !AJMatch(key, 0, "goal_special_") || StrEqual(key[len-6], "_count")) continue;
        if (type == AJ_Bool)
        {
            special = true;
            if (text[start] == 't') count++;
        }
        else if (AJIsNumber(type))
        {
            strcopy(companion, sizeof(companion), key);
            strcopy(companion[len], sizeof(companion)-len, "_count");
            int ts, te, current, threshold;
            AJType tt;
            if (!AJMember(text, obj, companion, ts, te, tt) || !AJIsNumber(tt)) continue;
            special = true;
            if (type == AJ_Int && tt == AJ_Int && AJParseInt(text, start, end, current)
                    && AJParseInt(text, ts, te, threshold))
            {
                if (current >= threshold) count++;
            }
            else if (StringToFloat(text[start]) >= StringToFloat(text[ts])) count++;
        }
    }
    return special || (AchievementGetInt(text, obj, "count", count) && count >= 0);
}

#endif
