#include <iostream>
#include "LangLua.hpp"
#include <Script/Script.hpp>
#include <Script/Types.hpp>

std::set<std::string> LangLua::packagePath;
std::set<std::string> LangLua::packageCPath;

void setLuaPath(lua_State* L, const char* path, bool cpath = false)
{
    std::string field = cpath ? "cpath" : "path";
    lua_getglobal(L, "package");

    lua_getfield(L, -1, field.c_str());
    std::string cur_path = lua_tostring(L, -1);
    cur_path.append(";");
    cur_path.append(path);
    lua_pop(L, 1);
    lua_pushstring(L, cur_path.c_str());
    lua_setfield(L, -2, field.c_str());
    lua_pop(L, 1);
}

lib_t LangLua::GetInterface()
{
    return reinterpret_cast<lib_t>(lua);
}

LangLua::LangLua(lua_State *lua)
{
    this->lua = lua;
}

LangLua::LangLua()
{
    lua = luaL_newstate();
    luaL_openlibs(lua); // load all lua std libs

    std::string p, cp;
    for (auto& path : packagePath)
        p += path + ';';

    for (auto& path : packageCPath)
        cp += path + ';';

    setLuaPath(lua, p.c_str());
    setLuaPath(lua, cp.c_str(), true);

}

LangLua::~LangLua()
{

}

namespace
{
    // Error handler: the error as text (it may be any Lua value), then the stack
    int addTraceback(lua_State* lua)
    {
        const char* message = lua_tostring(lua, 1);

        if (message == nullptr)
            message = lua_pushfstring(lua, "(error object is a %s value)", luaL_typename(lua, 1));

        luaL_traceback(lua, lua, message, 1);
        return 1;
    }

    // Calls the function below its arguments on the stack, leaving one result; on an error, the stack is left as it
    // was before the function was pushed
    void callWithTraceback(lua_State* lua, int argumentCount)
    {
        const int handlerIndex = lua_gettop(lua) - argumentCount;
        lua_pushcfunction(lua, addTraceback);
        lua_insert(lua, handlerIndex);

        const int status = lua_pcall(lua, argumentCount, 1, handlerIndex);
        lua_remove(lua, handlerIndex);

        if (status != 0)
        {
            const char* message = lua_tostring(lua, -1);
            const std::string error = message != nullptr ? message : "unknown error";
            lua_pop(lua, 1);
            throw std::runtime_error(error);
        }
    }

    // A C++ function given something else than text where it needs some would crash on a null string: a Lua error
    // instead, which names the script
    template <unsigned int FunctionIndex>
    void checkStringArguments(lua_State* lua)
    {
        constexpr ScriptFunctionMetadata const& function = ScriptFunctions::functions[FunctionIndex];

        for (unsigned int i = 0; i < function.func.numargs; ++i)
        {
            if (function.func.types[i] == 's' && !lua_isstring(lua, i + 1))
                luaL_error(lua, "bad argument #%d to '%s' (string expected, got %s)", static_cast<int>(i + 1),
                    function.name, luaL_typename(lua, i + 1));
        }
    }
}

// Runs a C++ function called by a script; an exception in it is an error of the script that called it (a wrong index...),
// not the end of the server
template <int (*Function)(lua_State*)>
static int CallFromScript(lua_State* lua)
{
    try
    {
        return Function(lua);
    }
    catch (const std::exception& e)
    {
        luaL_where(lua, 1);
        lua_pushstring(lua, e.what());
        lua_concat(lua, 2);
    }
    return lua_error(lua);
}

// LuaFunctionDispatcher template struct for Lua function dispatch
template <unsigned int ArgIndex, unsigned int FunctionIndex>
struct LuaFunctionDispatcher {
    // Dispatch Lua function with the given arguments
    template <typename ReturnType, typename... Args>
    inline static ReturnType Dispatch(lua_State*&& lua, Args&&... args) {
        // Retrieve function data
        constexpr ScriptFunctionMetadata const& functionData = ScriptFunctions::functions[FunctionIndex];
        // Retrieve argument from the Lua stack
        auto argument = sol::stack::get<typename CharType<functionData.func.types[ArgIndex - 1]>::type>(lua, ArgIndex);
        // Recursively dispatch the Lua function
        return LuaFunctionDispatcher<ArgIndex - 1, FunctionIndex>::template Dispatch<ReturnType>(
            std::forward<lua_State*>(lua), argument, std::forward<Args>(args)...);
    }
};

// Specialization for LuaFunctionDispatcher when ArgIndex is 0
template <unsigned int FunctionIndex>
struct LuaFunctionDispatcher<0, FunctionIndex> {
    // Dispatch Lua function with the given arguments
    template <typename ReturnType, typename... Args>
    inline static ReturnType Dispatch(lua_State*&&, Args&&... args) {
        // Retrieve function data
        const ScriptFunctionData& functionData = ScriptFunctions::runtimeFunctions[FunctionIndex];
        // Call the C++ function using reinterpret_cast
        return reinterpret_cast<FunctionEllipsis<ReturnType>>(functionData.func.voidAddr())(std::forward<Args>(args)...);
    }
};

// Lua function wrapper for functions returning 'void'
template <unsigned int FunctionIndex>
static typename std::enable_if<ScriptFunctions::functions[FunctionIndex].func.ret == 'v', int>::type LuaFunctionWrapper(lua_State* lua) {
    checkStringArguments<FunctionIndex>(lua);
    // Dispatch the Lua function
    LuaFunctionDispatcher<ScriptFunctions::functions[FunctionIndex].func.numargs, FunctionIndex>::template Dispatch<void>(std::forward<lua_State*>(lua));
    return 0;
}

// Lua function wrapper for functions with non-void return types
template <unsigned int FunctionIndex>
static typename std::enable_if<ScriptFunctions::functions[FunctionIndex].func.ret != 'v', int>::type LuaFunctionWrapper(lua_State* lua) {
    checkStringArguments<FunctionIndex>(lua);
    // Dispatch the Lua function
    auto result = LuaFunctionDispatcher<ScriptFunctions::functions[FunctionIndex].func.numargs, FunctionIndex>::template Dispatch<
        typename CharType<ScriptFunctions::functions[FunctionIndex].func.ret>::type>(std::forward<lua_State*>(lua));
    // Push the result onto the Lua stack
    sol::stack::push(lua, result);
    return 1;
}

// Struct for defining Lua functions with names and wrappers
template <unsigned int FunctionIndex>
struct LuaFunctionDefinition {
    static constexpr LuaFunctionData FunctionInfo{
       ScriptFunctions::functions[FunctionIndex].name, CallFromScript<LuaFunctionWrapper<FunctionIndex>>
    };
};

template<> struct LuaFunctionDefinition<0> { static constexpr LuaFunctionData FunctionInfo{"CreateTimer", CallFromScript<LangLua::CreateTimer>}; };
template<> struct LuaFunctionDefinition<1> { static constexpr LuaFunctionData FunctionInfo{"CreateTimerEx", CallFromScript<LangLua::CreateTimerEx>}; };
template<> struct LuaFunctionDefinition<2> { static constexpr LuaFunctionData FunctionInfo{"MakePublic", CallFromScript<LangLua::MakePublic>}; };
template<> struct LuaFunctionDefinition<3> { static constexpr LuaFunctionData FunctionInfo{"CallPublic", CallFromScript<LangLua::CallPublic>}; };


#ifdef __arm__
template<std::size_t... Is>
struct indices {};
template<std::size_t N, std::size_t... Is>
struct build_indices : build_indices<N-1, N-1, Is...> {};
template<std::size_t... Is>
struct build_indices<0, Is...> : indices<Is...> {};
template<std::size_t N>
using IndicesFor = build_indices<N>;

template<size_t... Indices>
LuaFuctionData *functions(indices<Indices...>)
{

    static LuaFuctionData functions_[sizeof...(Indices)]{
            F_<Indices>::F...
    };

    static_assert(
            sizeof(functions_) / sizeof(functions_[0]) ==
            sizeof(ScriptFunctions::functions) / sizeof(ScriptFunctions::functions[0]),
            "Not all functions have been mapped to Lua");

    return functions_;
}
#else
template<unsigned int I>
struct LuaFunctionInitializer
{
    constexpr static void Initialize(LuaFunctionData *functions_)
    {
        functions_[I] = LuaFunctionDefinition<I>::FunctionInfo;
        LuaFunctionInitializer<I - 1>::Initialize(functions_);
    }
};

template<>
struct LuaFunctionInitializer<0>
{
    constexpr static void Initialize(LuaFunctionData *functions_)
    {
        functions_[0] = LuaFunctionDefinition<0>::FunctionInfo;
    }
};

template<size_t LastI>
LuaFunctionData *GetLuaFunctions()
{
    static LuaFunctionData functions_[LastI];
    LuaFunctionInitializer<LastI - 1>::Initialize(functions_);

    static_assert(
        sizeof(functions_) / sizeof(functions_[0]) ==
        sizeof(ScriptFunctions::functions) / sizeof(ScriptFunctions::functions[0]),
        "Not all functions have been mapped to Lua");

    return functions_;
}
#endif

void LangLua::LoadProgram(const char *filename)
{
    int err = 0;

    if ((err =luaL_loadfile(lua, filename)) != 0)
        throw std::runtime_error("Lua script " + std::string(filename) + " error (" + std::to_string(err) + "): \"" +
                            std::string(lua_tostring(lua, -1)) + "\"");

    constexpr auto functions_n = sizeof(ScriptFunctions::functions) / sizeof(ScriptFunctions::functions[0]);

#ifdef __arm__
    LuaFunctionData *functions_ = GetLuaFunctions(IndicesFor<functions_n>{});
#else
    LuaFunctionData *functions_ = GetLuaFunctions<sizeof(ScriptFunctions::functions) / sizeof(ScriptFunctions::functions[0])>();
#endif
    sol::state_view solLua(lua);
    sol::table tes3mp = solLua.create_named_table("tes3mp");
    for (unsigned i = 0; i < functions_n; i++)
        tes3mp.set_function(functions_[i].name, functions_[i].func);

if ((err = lua_pcall(lua, 0, 0, 0)) != 0) // Run once script for load in memory.
    throw std::runtime_error("Lua script " + std::string(filename) + " error (" + std::to_string(err) + "): \"" +
                        std::string(lua_tostring(lua, -1)) + "\"");

}

int LangLua::FreeProgram()
{
    lua_close(lua);
    return 0;
}

bool LangLua::IsCallbackPresent(const char *name)
{
    return sol::state_view(lua)[name].get_type() == sol::type::function;
}

boost::any LangLua::Call(const char *name, const char *argl, int buf, ...)
{
    va_list vargs;
    va_start(vargs, buf);

    int n_args = (int)(strlen(argl));

    lua_getglobal(lua, name);

    for (int index = 0; index < n_args; index++)
    {
        switch (argl[index])
        {
            case 'i':
                sol::stack::push(lua, va_arg(vargs, unsigned int));
                break;

            case 'q':
                sol::stack::push(lua, va_arg(vargs, signed int));
                break;

            case 'l':
                sol::stack::push(lua, va_arg(vargs, unsigned long long));
                break;

            case 'w':
                sol::stack::push(lua, va_arg(vargs, signed long long));
                break;

            case 'f':
                sol::stack::push(lua, va_arg(vargs, double));
                break;

            case 'p':
                sol::stack::push(lua, va_arg(vargs, void*));
                break;

            case 's':
                sol::stack::push(lua, va_arg(vargs, const char*));
                break;

            case 'b':
                sol::stack::push(lua, (bool) va_arg(vargs, int));
                break;

            default:
                throw std::runtime_error(std::string("C++ call: Unknown argument identifier ") + argl[index]);
        }
    }

    va_end(vargs);

    callWithTraceback(lua, n_args);
    boost::any ret;
    if (lua_isstring(lua, -1))       ret = boost::any(std::string(lua_tostring(lua, -1)));
    else if (lua_isnumber(lua, -1))  ret = boost::any(lua_tonumber(lua, -1));
    else if (lua_isboolean(lua, -1)) ret = boost::any((bool)lua_toboolean(lua, -1));
    lua_pop(lua, 1);
    return ret;
}

boost::any LangLua::Call(const char *name, const char *argl, const std::vector<boost::any> &args)
{
    int n_args = (int)(strlen(argl));

    lua_getglobal(lua, name);

    for (int index = 0; index < n_args; index++)
    {
        switch (argl[index])
        {
            case 'i':
                sol::stack::push(lua, boost::any_cast<unsigned int>(args.at(index)));
                break;

            case 'q':
                sol::stack::push(lua, boost::any_cast<signed int>(args.at(index)));
                break;

            case 'l':
                sol::stack::push(lua, boost::any_cast<unsigned long long>(args.at(index)));
                break;

            case 'w':
                sol::stack::push(lua, boost::any_cast<signed long long>(args.at(index)));
                break;

            case 'f':
                sol::stack::push(lua, boost::any_cast<double>(args.at(index)));
                break;

            case 'p':
                sol::stack::push(lua, boost::any_cast<void *>(args.at(index)));
                break;

            case 's':
                if (const std::string *text = boost::any_cast<std::string>(&args.at(index)))
                    sol::stack::push(lua, *text);
                else
                    sol::stack::push(lua, boost::any_cast<const char *>(args.at(index)));
                break;

            case 'b':
                sol::stack::push(lua, (bool)boost::any_cast<int>(args.at(index)));
                break;
            default:
                throw std::runtime_error(std::string("Lua call: Unknown argument identifier ") + argl[index]);
        }
    }

    callWithTraceback(lua, n_args);
    boost::any ret;
    if (lua_isstring(lua, -1))       ret = boost::any(std::string(lua_tostring(lua, -1)));
    else if (lua_isnumber(lua, -1))  ret = boost::any(lua_tonumber(lua, -1));
    else if (lua_isboolean(lua, -1)) ret = boost::any((bool)lua_toboolean(lua, -1));
    lua_pop(lua, 1);
    return ret;
}

void LangLua::AddPackagePath(const std::string& path)
{
    packagePath.emplace(path);
}

void LangLua::AddPackageCPath(const std::string& path)
{
    packageCPath.emplace(path);
}
