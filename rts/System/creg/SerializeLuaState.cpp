/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "SerializeLuaState.h"

#include "VarTypes.h"

#ifndef UNIT_TEST
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/TimeProfiler.h"
#endif

#include "lib/lua/src/ltable.h"
#include "System/Exceptions.h"
#include "System/Sync/SHA512.hpp"
#include "System/UnorderedMap.hpp"
#include "System/StringUtil.h"
#include "System/Log/ILog.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>
#include <type_traits>
#include <unordered_set>
#include <vector>

struct creg_lua_State;
struct creg_Proto;
struct creg_UpVal;
struct creg_Node;
struct creg_Table;
union creg_GCObject;
struct creg_TString;

#define ASSERT_SIZE(structName) static_assert(sizeof(creg_ ## structName) == sizeof(structName), #structName " Size mismatch");

static_assert(LUAI_EXTRASPACE == 0, "LUAI_EXTRASPACE isn't 0");

static bool IsValidLuaValueTag(int tt);

class LuaContext{
public:
	LuaContext() = default;
	void* alloc(size_t n) const {
		assert(context != nullptr && frealloc != nullptr);
		return frealloc(context, nullptr, 0, n);
	}
	void SetContext(void* newLcd, lua_Alloc newfrealloc, lua_CFunction newPanic) { context = newLcd; frealloc = newfrealloc; panic = newPanic; }
	void SetMainthread(lua_State* L) { mainthread = L; }
	lua_CFunction GetPanic() const { return panic; }
	void* GetContext() const { return context; }
	lua_Alloc Getfrealloc() const { return frealloc; }
	lua_State* GetMainthread() const { return mainthread; }
private:
	void* context = nullptr;
	lua_Alloc frealloc = nullptr;
	lua_CFunction panic = nullptr;
	lua_State* mainthread;
};

void freeProtector(void *m) {
	assert(false);
}

void* allocProtector(size_t size) {
	assert(false);
	return nullptr;
}


static LuaContext luaContext;

// Used for hackish heuristic for deciphering lightuserdata
static bool inClosure = false;

// C functions in lua have to be specially registered in order to
// be serialized correctly
static spring::unsynced_map<std::string, lua_CFunction> nameToFunc;
static spring::unsynced_map<lua_CFunction, std::string> funcToName;


/*
 * Copied from lfunc.h
 */


#define sizeCclosure(n)	(lua_cast(int, sizeof(CClosure)) + \
                         lua_cast(int, sizeof(TValue)*((n)-1)))

#define sizeLclosure(n)	(lua_cast(int, sizeof(LClosure)) + \
                         lua_cast(int, sizeof(TValue *)*((n)-1)))


/*
 * Converted from lobject.h
 */

#define creg_CommonHeader creg_GCObject* next; lu_byte tt; lu_byte marked
#define CR_COMMON_HEADER() CR_MEMBER(next), CR_MEMBER(tt), CR_MEMBER(marked)

union creg_Value{
	creg_GCObject *gc;
	void *p;
	lua_Number n;
	int b;
};

struct creg_TValue {
	CR_DECLARE_STRUCT(creg_TValue)
	creg_Value value;
	int tt;
	void Serialize(creg::ISerializer* s);
};

ASSERT_SIZE(TValue)

union creg_TKey {
	struct {
		creg_Value value;
		int tt;
		creg_Node *next;  /* for chaining */
	} nk;
	creg_TValue tvk;
};


struct creg_Node {
	CR_DECLARE_STRUCT(creg_Node)
	creg_TValue i_val;
	creg_TKey i_key;
	void Serialize(creg::ISerializer* s);
};

ASSERT_SIZE(Node)


struct creg_Table {
	CR_DECLARE_STRUCT(creg_Table)
	creg_CommonHeader;
	lu_byte flags;  /* 1<<p means tagmethod(p) is not present */
	lu_byte lsizenode;  /* log2 of size of `node' array */
	creg_Table *metatable;
	creg_TValue *array;  /* array part */
	creg_Node *node;
	creg_Node *lastfree;  /* any free position is before this position */
	creg_GCObject *gclist;
	int sizearray;  /* size of `array' array */
	void Serialize(creg::ISerializer* s);
	void PostLoad();
};

ASSERT_SIZE(Table)


struct creg_LocVar {
	CR_DECLARE_STRUCT(creg_LocVar)
	creg_TString *varname;
	int startpc;  /* first point where variable is active */
	int endpc;    /* first point where variable is dead */
};

ASSERT_SIZE(LocVar)


struct creg_Proto {
	CR_DECLARE_STRUCT(creg_Proto)
	creg_CommonHeader;
	creg_TValue *k;  /* constants used by the function */
	Instruction *code;
	creg_Proto **p;  /* functions defined inside the function */
	int *lineinfo;  /* map from opcodes to source lines */
	creg_LocVar *locvars;  /* information about local variables */
	creg_TString **upvalues;  /* upvalue names */
	creg_TString *source;
	int sizeupvalues;
	int sizek;  /* size of `k' */
	int sizecode;
	int sizelineinfo;
	int sizep;  /* size of `p' */
	int sizelocvars;
	int linedefined;
	int lastlinedefined;
	creg_GCObject *gclist;
	lu_byte nups;  /* number of upvalues */
	lu_byte numparams;
	lu_byte is_vararg;
	lu_byte maxstacksize;
	void Serialize(creg::ISerializer* s);
	void PostLoad();
};


ASSERT_SIZE(Proto)


struct creg_UpVal {
	CR_DECLARE_STRUCT(creg_UpVal)
	creg_CommonHeader;
	creg_TValue *v;  /* points to stack or to its own value */
	union {
		creg_TValue value;  /* the value (when closed) */
		struct {  /* double linked list (when open) */
			struct creg_UpVal *prev;
			struct creg_UpVal *next;
		} l;
	} u;
	void Serialize(creg::ISerializer* s);
	void PostLoad();
};

ASSERT_SIZE(UpVal)


struct creg_TString {
	CR_DECLARE_STRUCT(creg_TString)
	union {
		L_Umaxalign dummy;  /* ensures maximum alignment for strings */
		struct {
			creg_CommonHeader;
			lu_byte reserved;
			unsigned int hash;
			size_t len;
		} tsv;
	} u;
	void Serialize(creg::ISerializer* s);
	size_t GetSize();
};

ASSERT_SIZE(TString)

#define creg_ClosureHeader \
	creg_CommonHeader; lu_byte isC; lu_byte nupvalues; creg_GCObject *gclist; \
	creg_Table *env

#define CR_CLOSURE_HEADER() CR_COMMON_HEADER(), CR_MEMBER(isC), CR_MEMBER(nupvalues), CR_IGNORED(gclist), \
	CR_MEMBER(env)

struct creg_CClosure {
	CR_DECLARE_STRUCT(creg_CClosure)
	creg_ClosureHeader;
	lua_CFunction f;
	creg_TValue upvalue[1];
	void Serialize(creg::ISerializer* s);
	size_t GetSize();
};

ASSERT_SIZE(CClosure)

struct creg_LClosure {
	CR_DECLARE_STRUCT(creg_LClosure)
	creg_ClosureHeader;
	creg_Proto *p;
	creg_UpVal *upvals[1];
	void Serialize(creg::ISerializer* s);
	void PostLoad();
	size_t GetSize();
};

ASSERT_SIZE(LClosure)

union creg_Closure {
	creg_CClosure c;
	creg_LClosure l;
};

ASSERT_SIZE(Closure)


struct creg_Udata {
	CR_DECLARE_STRUCT(creg_Udata)
	union {
		L_Umaxalign dummy;  /* ensures maximum alignment for strings */
		struct {
			creg_CommonHeader;
			creg_Table *metatable;
			creg_Table *env;
			size_t len;
		} uv;
	} u;
	void Serialize(creg::ISerializer* s);
	size_t GetSize();
};

ASSERT_SIZE(Udata)


creg_Node* GetDummyNode()
{
	static creg_Node* dummyNode = nullptr;
	if (dummyNode != nullptr)
		return dummyNode;

	lua_State* L = lua_open();
	lua_newtable(L);
	creg_Table* t = (creg_Table*) lua_topointer(L, -1);
	dummyNode = t->node;
	lua_close(L);

	return dummyNode;
}


/*
 * Converted from lstate.h
 */

struct creg_stringtable {
	CR_DECLARE_STRUCT(creg_stringtable)
	creg_GCObject **hash;
	lu_int32 nuse;  /* number of elements */
	int size;
	void Serialize(creg::ISerializer* s);
};

ASSERT_SIZE(stringtable)


struct creg_global_State {
	CR_DECLARE_STRUCT(creg_global_State)
	creg_stringtable strt;  /* hash table for strings */
	lua_Alloc frealloc;  /* function to reallocate memory */
	void *ud;         /* auxiliary data to `frealloc' */
	lu_byte currentwhite;
	lu_byte gcstate;  /* state of garbage collector */
	int sweepstrgc;  /* position of sweep in `strt' */
	creg_GCObject *rootgc;  /* list of all collectable objects */
	creg_GCObject **sweepgc;  /* position of sweep in `rootgc' */
	creg_GCObject *gray;  /* list of gray objects */
	creg_GCObject *grayagain;  /* list of objects to be traversed atomically */
	creg_GCObject *weak;  /* list of weak tables (to be cleared) */
	creg_GCObject *tmudata;  /* last element of list of userdata to be GC */
	Mbuffer buff;  /* temporary buffer for string concatenation */
	lu_mem GCthreshold;
	lu_mem totalbytes;  /* number of bytes currently allocated */
	lu_mem estimate;  /* an estimate of number of bytes actually in use */
	lu_mem gcdept;  /* how much GC is `behind schedule' */
	int gcpause;  /* size of pause between successive GCs */
	int gcstepmul;  /* GC `granularity' */
	lua_CFunction panic;  /* to be called in unprotected errors */
	creg_TValue l_registry;
	creg_lua_State *mainthread;
	creg_UpVal uvhead;  /* head of double-linked list of all open upvalues */
	creg_Table *mt[NUM_TAGS];  /* metatables for basic types */
	creg_TString *tmname[TM_N];  /* array with tag-method names */

	//SPRING additions
	lua_Func_fopen  fopen_func;
	lua_Func_popen  popen_func;
	lua_Func_pclose pclose_func;
	lua_Func_system system_func;
	lua_Func_remove remove_func;
	lua_Func_rename rename_func;
	void Serialize(creg::ISerializer* s);
	void PostLoad();
};

ASSERT_SIZE(global_State)


struct creg_lua_State {
	CR_DECLARE_STRUCT(creg_lua_State)
	creg_CommonHeader;
	lu_byte status;
	StkId top;  /* first free slot in the stack */
	StkId base;  /* base of current function */
	creg_global_State *l_G;
	CallInfo *ci;  /* call info for current function */
	const Instruction *savedpc;  /* `savedpc' of current function */
	StkId stack_last;  /* last free slot in the stack */
	StkId stack;  /* stack base */
	CallInfo *end_ci;  /* points after end of ci array*/
	CallInfo *base_ci;  /* array of CallInfo's */
	int stacksize;
	int size_ci;  /* size of array `base_ci' */
	unsigned short nCcalls;  /* number of nested C calls */
	unsigned short baseCcalls;  /* nested C calls when resuming coroutine */
	lu_byte hookmask;
	lu_byte allowhook;
	int basehookcount;
	int hookcount;
	lua_Hook hook;
	creg_TValue l_gt;  /* table of globals */
	creg_TValue env;  /* temporary place for environments */
	creg_GCObject *openupval;  /* list of open upvalues in this stack */
	creg_GCObject *gclist;
	struct lua_longjmp *errorJmp;  /* current error recover point */
	ptrdiff_t errfunc;  /* current error handling function (stack index) */
	void Serialize(creg::ISerializer* s);
	void PostLoad();
};

ASSERT_SIZE(lua_State)


union creg_GCObject {
	GCheader gch;
	creg_TString ts;
	creg_Udata u;
	creg_Closure cl;
	creg_Table h;
	creg_Proto p;
	creg_UpVal uv;
	creg_lua_State th;
};


// Validation limits for untrusted (network) snapshots.
static constexpr int MAX_LUA_VECTOR_COUNT = 1 << 24;
static constexpr size_t MAX_LUA_VECTOR_BYTES = size_t(256) << 20;
static constexpr size_t MAX_LUA_STRING_LEN = size_t(64) << 20;
static constexpr int MAX_LUA_STACK_SIZE = 1 << 20;
static constexpr int MAX_LUA_CI_SIZE = 1 << 20;
static constexpr int MAX_LUA_PROTO_DEPTH = 64;
static constexpr int MAX_LUA_PROTO_NODES = 1 << 20;

static const creg::LuaCodeAllowlist* activeLuaLoadAllowlist = nullptr;
static std::shared_ptr<creg::LuaCodeAllowlist> runtimeLuaCodeAllowlist;

static void LuaCorrupt(const std::string& msg)
{
	throw content_error("[LuaState] corrupt snapshot: " + msg);
}

static bool IsValidLuaValueTag(int tt)
{
	return (tt >= LUA_TNIL && tt <= LUA_TTHREAD) || tt == LUA_TDEADKEY;
}

static void CheckLuaVectorCount(uint64_t count, size_t elemSize, const char* what)
{
	if (count > uint64_t(MAX_LUA_VECTOR_COUNT) || (elemSize > 0 && count > (MAX_LUA_VECTOR_BYTES / elemSize)))
		LuaCorrupt(std::string(what) + " count out of range");
}

static constexpr size_t MAX_CANONICAL_PROTO_BYTES = size_t(64) << 20;

static void AppendCanonicalBytes(std::vector<uint8_t>& out, const void* data, size_t size)
{
	if (size > MAX_CANONICAL_PROTO_BYTES || out.size() > MAX_CANONICAL_PROTO_BYTES - size)
		LuaCorrupt("prototype canonical form too large");
	const uint8_t* p = static_cast<const uint8_t*>(data);
	out.insert(out.end(), p, p + size);
}

static void AppendCanonicalU8(std::vector<uint8_t>& out, uint8_t v)
{
	out.push_back(v);
}

static void AppendCanonicalU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back(uint8_t(v & 0xff));
	out.push_back(uint8_t((v >> 8) & 0xff));
	out.push_back(uint8_t((v >> 16) & 0xff));
	out.push_back(uint8_t((v >> 24) & 0xff));
}

static void AppendCanonicalF32(std::vector<uint8_t>& out, float v)
{
	uint32_t bits = 0;
	std::memcpy(&bits, &v, sizeof(bits));
	AppendCanonicalU32(out, bits);
}

static void AppendCanonicalString(std::vector<uint8_t>& out, const TString* ts)
{
	if (ts == nullptr)
		LuaCorrupt("null string in prototype");
	if (ts->tsv.len > MAX_LUA_STRING_LEN)
		LuaCorrupt("prototype string too long");
	AppendCanonicalU32(out, uint32_t(ts->tsv.len));
	AppendCanonicalBytes(out, getstr(ts), ts->tsv.len);
}

static void AppendCanonicalProto(const Proto* p, std::vector<uint8_t>& out, std::vector<const Proto*>& stack, int depth, int& nodeCount)
{
	if (p == nullptr)
		LuaCorrupt("null prototype");
	if (depth > MAX_LUA_PROTO_DEPTH)
		LuaCorrupt("prototype nesting too deep");
	if (++nodeCount > MAX_LUA_PROTO_NODES)
		LuaCorrupt("too many prototypes");
	if (std::find(stack.begin(), stack.end(), p) != stack.end())
		LuaCorrupt("cyclic prototype graph");

	if (p->sizecode < 0 || p->sizek < 0 || p->sizep < 0 || p->sizeupvalues < 0 || p->sizelineinfo < 0 || p->sizelocvars < 0)
		LuaCorrupt("negative prototype count");
	if ((p->sizecode > 0 && p->code == nullptr) || (p->sizek > 0 && p->k == nullptr) || (p->sizep > 0 && p->p == nullptr))
		LuaCorrupt("null prototype array");

	stack.push_back(p);

	AppendCanonicalU32(out, uint32_t(p->sizecode));
	for (int i = 0; i < p->sizecode; ++i)
		AppendCanonicalU32(out, uint32_t(p->code[i]));

	AppendCanonicalU32(out, uint32_t(p->sizek));
	for (int i = 0; i < p->sizek; ++i) {
		const TValue* v = &p->k[i];
		AppendCanonicalU8(out, uint8_t(ttype(v)));
		switch (ttype(v)) {
			case LUA_TNIL: {
			} break;
			case LUA_TBOOLEAN: {
				AppendCanonicalU8(out, bvalue(v) != 0 ? 1 : 0);
			} break;
			case LUA_TNUMBER: {
				AppendCanonicalF32(out, float(nvalue(v)));
			} break;
			case LUA_TSTRING: {
				AppendCanonicalString(out, rawtsvalue(v));
			} break;
			default: {
				LuaCorrupt("invalid constant type in prototype");
			} break;
		}
	}

	AppendCanonicalU32(out, uint32_t(p->sizep));
	for (int i = 0; i < p->sizep; ++i)
		AppendCanonicalProto(p->p[i], out, stack, depth + 1, nodeCount);

	AppendCanonicalU8(out, p->nups);
	AppendCanonicalU8(out, p->numparams);
	AppendCanonicalU8(out, p->is_vararg);
	AppendCanonicalU8(out, p->maxstacksize);

	stack.pop_back();
}

static std::string ComputeProtoDigest(const Proto* p)
{
	std::vector<uint8_t> canonical;
	canonical.reserve(256);
	std::vector<const Proto*> stack;
	int nodeCount = 0;
	AppendCanonicalProto(p, canonical, stack, 0, nodeCount);

	sha512::raw_digest digest;
	sha512::calc_digest(canonical.data(), canonical.size(), digest.data());
	return std::string(reinterpret_cast<const char*>(digest.data()), digest.size());
}

static void CollectProtoDigests(const Proto* p, std::unordered_set<std::string>& digests, std::vector<const Proto*>& stack, int depth, int& nodeCount)
{
	if (p == nullptr)
		LuaCorrupt("null prototype");
	if (depth > MAX_LUA_PROTO_DEPTH)
		LuaCorrupt("prototype nesting too deep");
	if (++nodeCount > MAX_LUA_PROTO_NODES)
		LuaCorrupt("too many prototypes");
	if (std::find(stack.begin(), stack.end(), p) != stack.end())
		LuaCorrupt("cyclic prototype graph");

	digests.insert(ComputeProtoDigest(p));

	stack.push_back(p);
	for (int i = 0; i < p->sizep; ++i)
		CollectProtoDigests(p->p[i], digests, stack, depth + 1, nodeCount);
	stack.pop_back();
}

static void* AllowlistAlloc(void* /*ud*/, void* ptr, size_t /*osize*/, size_t nsize)
{
	if (nsize == 0) {
		std::free(ptr);
		return nullptr;
	}
	return std::realloc(ptr, nsize);
}

struct creg::LuaCodeAllowlist::Impl
{
	std::unordered_set<std::string> digests;
	std::unordered_set<lua_CFunction> cFunctions;
	lua_State* parseState = nullptr;

	Impl()
	{
		parseState = lua_newstate(AllowlistAlloc, nullptr);
	}
	~Impl()
	{
		if (parseState != nullptr)
			lua_close(parseState);
	}
};

namespace {
	int AbsIndex(lua_State* L, int idx)
	{
		return idx > 0 || idx <= LUA_REGISTRYINDEX ? idx : lua_gettop(L) + idx + 1;
	}

	void CollectReachableCFunctions(lua_State* L, int idx, std::unordered_set<const void*>& visited, std::unordered_set<lua_CFunction>& out, int depth)
	{
		if (depth > 32)
			return;

		idx = AbsIndex(L, idx);
		const int type = lua_type(L, idx);
		if (type == LUA_TFUNCTION) {
			if (lua_iscfunction(L, idx)) {
				lua_CFunction f = lua_tocfunction(L, idx);
				if (f != nullptr)
					out.insert(f);
			}
			for (int i = 1; ; ++i) {
				if (lua_getupvalue(L, idx, i) == nullptr)
					break;
				CollectReachableCFunctions(L, -1, visited, out, depth + 1);
				lua_pop(L, 1);
			}
			return;
		}
		if (type == LUA_TTABLE) {
			const void* ptr = lua_topointer(L, idx);
			if (ptr == nullptr || !visited.insert(ptr).second)
				return;

			lua_pushnil(L);
			while (lua_next(L, idx) != 0) {
				CollectReachableCFunctions(L, -2, visited, out, depth + 1);
				CollectReachableCFunctions(L, -1, visited, out, depth + 1);
				lua_pop(L, 1);
			}
			if (lua_getmetatable(L, idx) != 0) {
				CollectReachableCFunctions(L, -1, visited, out, depth + 1);
				lua_pop(L, 1);
			}
		}
	}
}

creg::LuaCodeAllowlist::LuaCodeAllowlist()
	: impl(std::make_unique<Impl>())
{}

creg::LuaCodeAllowlist::~LuaCodeAllowlist() = default;

void creg::LuaCodeAllowlist::AddSource(const std::string& source, const std::string& chunkName)
{
	if (impl == nullptr || impl->parseState == nullptr)
		LuaCorrupt("failed to create Lua code allowlist parser");

	lua_State* L = impl->parseState;
	lua_settop(L, 0);

	const int error = luaL_loadbuffer(L, source.data(), source.size(), chunkName.c_str());
	if (error != 0) {
		LOG_L(L_WARNING, "[LuaCodeAllowlist] ignoring invalid source \"%s\": %s", chunkName.c_str(), lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
		lua_settop(L, 0);
		return;
	}

	if (L->top <= L->stack || !ttisfunction(L->top - 1) || clvalue(L->top - 1)->l.isC) {
		LuaCorrupt("Lua parser did not return a Lua prototype");
	}

	const Proto* p = clvalue(L->top - 1)->l.p;
	std::vector<const Proto*> stack;
	int nodeCount = 0;
	CollectProtoDigests(p, impl->digests, stack, 0, nodeCount);
	lua_settop(L, 0);
}

size_t creg::LuaCodeAllowlist::Size() const
{
	return impl != nullptr ? impl->digests.size() : 0;
}

size_t creg::LuaCodeAllowlist::CFunctionCount() const
{
	return impl != nullptr ? impl->cFunctions.size() : 0;
}

void creg::LuaCodeAllowlist::AddCFunctionsFromState(lua_State* L)
{
	if (impl == nullptr || L == nullptr)
		return;

	const int top = lua_gettop(L);
	std::unordered_set<const void*> visited;

	lua_pushvalue(L, LUA_GLOBALSINDEX);
	CollectReachableCFunctions(L, -1, visited, impl->cFunctions, 0);
	lua_pop(L, 1);

	lua_getregistry(L);
	CollectReachableCFunctions(L, -1, visited, impl->cFunctions, 0);
	lua_pop(L, 1);

	lua_settop(L, top);
}

bool creg::ValidateLuaCFunctionForLoad(lua_CFunction f, const LuaCodeAllowlist* allowlist)
{
	if (allowlist == nullptr)
		return true;
	return allowlist->impl != nullptr && allowlist->impl->cFunctions.find(f) != allowlist->impl->cFunctions.end();
}

bool creg::ValidateLuaProtoForLoad(const void* proto, const LuaCodeAllowlist* allowlist)
{
	if (allowlist == nullptr)
		return true;
	const Proto* p = static_cast<const Proto*>(proto);
	return allowlist->impl != nullptr && allowlist->impl->digests.find(ComputeProtoDigest(p)) != allowlist->impl->digests.end();
}

bool creg::ValidateLuaClosureOnStack(lua_State* L, int index, const LuaCodeAllowlist* allowlist)
{
	if (allowlist == nullptr)
		return true;
	if (!lua_isfunction(L, index) || lua_iscfunction(L, index))
		return false;

	const Closure* cl = static_cast<const Closure*>(lua_topointer(L, index));
	if (cl == nullptr || cl->l.isC || cl->l.p == nullptr)
		return false;
	return ValidateLuaProtoForLoad(cl->l.p, allowlist);
}

void creg::SetActiveLuaCodeAllowlist(const LuaCodeAllowlist* allowlist)
{
	activeLuaLoadAllowlist = allowlist;
}

const creg::LuaCodeAllowlist* creg::GetActiveLuaCodeAllowlist()
{
	return activeLuaLoadAllowlist;
}

void creg::SetRuntimeLuaCodeAllowlist(std::shared_ptr<LuaCodeAllowlist> allowlist)
{
	runtimeLuaCodeAllowlist = std::move(allowlist);
}

const std::shared_ptr<creg::LuaCodeAllowlist>& creg::GetRuntimeLuaCodeAllowlist()
{
	return runtimeLuaCodeAllowlist;
}

void creg::ClearRuntimeLuaCodeAllowlist()
{
	runtimeLuaCodeAllowlist.reset();
}

bool creg::ValidateLuaClosureOnStack(lua_State* L, int index)
{
	if (runtimeLuaCodeAllowlist == nullptr)
		return false;
	return ValidateLuaClosureOnStack(L, index, runtimeLuaCodeAllowlist.get());
}

// Specialization because we have to figure the real class and not
// serialize GCObject* pointers.
namespace creg {
template<>
class ObjectPointerType<creg_GCObject> : public IType
{
public:
	ObjectPointerType() : IType(sizeof(creg_GCObject*)) { }
	void Serialize(ISerializer *s, void *instance) override{
		void **ptr = (void**)instance;
		int tt;
		creg_GCObject *gco = (creg_GCObject *) *ptr;
		if (s->IsWriting())
			tt = gco == nullptr ? LUA_TNONE : gco->gch.tt;

		s->SerializeInt(&tt, sizeof(tt));

		if (tt == LUA_TNONE) {
			if(!s->IsWriting())
				*ptr = nullptr;

			return;
		}

		Class *c = nullptr;

		switch(tt) {
			case LUA_TSTRING: { c = creg_TString::StaticClass(); break; }
			case LUA_TUSERDATA: { c = creg_Udata::StaticClass(); break; }
			case LUA_TFUNCTION: {
				bool isC;
				if (s->IsWriting())
					isC = gco->cl.c.isC;

				s->SerializeInt(&isC, sizeof(isC));
				if (isC) {
					c = creg_CClosure::StaticClass();
				} else {
					c = creg_LClosure::StaticClass();
				}
				break;
				}
			case LUA_TTABLE: { c = creg_Table::StaticClass(); break; }
			case LUA_TPROTO: { c = creg_Proto::StaticClass(); break; }
			case LUA_TUPVAL: { c = creg_UpVal::StaticClass(); break; }
			case LUA_TTHREAD: { c = creg_lua_State::StaticClass(); break; }
			default: {
				if (!s->IsWriting())
					LuaCorrupt("invalid GC object type " + IntToString(tt));
				assert(false);
				return;
			}
		}

		s->SerializeObjectPtr(ptr, c);
	}
	std::string GetName() const override {
		return "creg_GCObject*";
	}
};
}


struct creg_LG {
	CR_DECLARE_STRUCT(creg_LG)
	creg_lua_State l;
	creg_global_State g;
};


CR_BIND_POOL(creg_TValue, , allocProtector, freeProtector)
CR_REG_METADATA(creg_TValue, (
	CR_IGNORED(value), //union
	CR_MEMBER(tt),
	CR_SERIALIZER(Serialize)
))


CR_BIND_POOL(creg_Node, , allocProtector, freeProtector)
CR_REG_METADATA(creg_Node, (
	CR_MEMBER(i_val),
	CR_IGNORED(i_key),
	CR_SERIALIZER(Serialize)
))


CR_BIND_POOL(creg_Table, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_Table, (
	CR_COMMON_HEADER(),
	CR_MEMBER(flags),
	CR_MEMBER(lsizenode),
	CR_MEMBER(metatable),
	CR_IGNORED(array), //vector
	CR_IGNORED(node), //vector
	CR_IGNORED(lastfree), //serialized separately
	CR_IGNORED(gclist), //probably unneeded
	CR_MEMBER(sizearray),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad)
))


CR_BIND_POOL(creg_LocVar, , allocProtector, freeProtector)
CR_REG_METADATA(creg_LocVar, (
	CR_MEMBER(varname),
	CR_MEMBER(startpc),
	CR_MEMBER(endpc)
))


CR_BIND_POOL(creg_Proto, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_Proto, (
	CR_COMMON_HEADER(),
	CR_IGNORED(k), // vector
	CR_IGNORED(code), // vector
	CR_IGNORED(p), // vector
	CR_IGNORED(lineinfo), // vector
	CR_IGNORED(locvars), // vector
	CR_IGNORED(upvalues), // vector
	CR_MEMBER(source),
	CR_MEMBER(sizeupvalues),
	CR_MEMBER(sizek),
	CR_MEMBER(sizecode),
	CR_MEMBER(sizelineinfo),
	CR_MEMBER(sizep),
	CR_MEMBER(sizelocvars),
	CR_MEMBER(linedefined),
	CR_MEMBER(lastlinedefined),
	CR_IGNORED(gclist), //probably unneeded
	CR_MEMBER(nups),
	CR_MEMBER(numparams),
	CR_MEMBER(is_vararg),
	CR_MEMBER(maxstacksize),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad)
))


CR_BIND_POOL(creg_UpVal, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_UpVal, (
	CR_COMMON_HEADER(),
	CR_MEMBER(v),
	CR_IGNORED(u), //union
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad)
))


CR_BIND_POOL(creg_TString, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_TString, (
	CR_IGNORED(u), //union
	CR_SERIALIZER(Serialize),
	CR_GETSIZE(GetSize)
))


CR_BIND_POOL(creg_CClosure, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_CClosure, (
	CR_CLOSURE_HEADER(),
	CR_IGNORED(f),
	CR_IGNORED(upvalue),
	CR_SERIALIZER(Serialize),
	CR_GETSIZE(GetSize)
))


CR_BIND_POOL(creg_LClosure, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_LClosure, (
	CR_CLOSURE_HEADER(),
	CR_MEMBER(p),
	CR_IGNORED(upvals),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad),
	CR_GETSIZE(GetSize)
))


CR_BIND_POOL(creg_Udata, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_Udata, (
	CR_IGNORED(u),
	CR_SERIALIZER(Serialize),
	CR_GETSIZE(GetSize)
))



CR_BIND_POOL(creg_stringtable, , allocProtector, freeProtector)
CR_REG_METADATA(creg_stringtable, (
	CR_IGNORED(hash), //vector
	CR_MEMBER(nuse),
	CR_MEMBER(size),
	CR_SERIALIZER(Serialize)
))


CR_BIND_POOL(creg_global_State, , allocProtector, freeProtector)
CR_REG_METADATA(creg_global_State, (
	CR_MEMBER(strt),
	CR_IGNORED(frealloc),
	CR_IGNORED(ud),
	CR_MEMBER(currentwhite),
	CR_MEMBER(gcstate),
	CR_MEMBER(sweepstrgc),
	CR_MEMBER(rootgc),
	CR_IGNORED(sweepgc),
	CR_MEMBER(gray),
	CR_MEMBER(grayagain),
	CR_MEMBER(weak),
	CR_MEMBER(tmudata),
	CR_IGNORED(buff), // this is a temporary buffer, no need to store
	CR_MEMBER(GCthreshold),
	CR_MEMBER(totalbytes),
	CR_MEMBER(estimate),
	CR_MEMBER(gcdept),
	CR_MEMBER(gcpause),
	CR_MEMBER(gcstepmul),
	CR_IGNORED(panic),
	CR_MEMBER(l_registry),
	CR_MEMBER(mainthread),
	CR_MEMBER(uvhead),
	CR_MEMBER(mt),
	CR_MEMBER(tmname),
	CR_IGNORED(fopen_func),
	CR_IGNORED(popen_func),
	CR_IGNORED(pclose_func),
	CR_IGNORED(system_func),
	CR_IGNORED(remove_func),
	CR_IGNORED(rename_func),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad)
))


CR_BIND_POOL(creg_lua_State, , luaContext.alloc, freeProtector)
CR_REG_METADATA(creg_lua_State, (
	CR_COMMON_HEADER(),
	CR_MEMBER(status),
	CR_IGNORED(top),
	CR_IGNORED(base),
	CR_MEMBER(l_G),
	CR_IGNORED(ci),
	CR_IGNORED(savedpc),
	CR_IGNORED(stack_last),
	CR_IGNORED(stack),
	CR_IGNORED(end_ci),
	CR_IGNORED(base_ci),
	CR_MEMBER(stacksize),
	CR_MEMBER(size_ci),
	CR_MEMBER(nCcalls),
	CR_MEMBER(baseCcalls),
	CR_MEMBER(hookmask),
	CR_MEMBER(allowhook),
	CR_MEMBER(basehookcount),
	CR_MEMBER(hookcount),
	CR_IGNORED(hook),
	CR_MEMBER(l_gt),
	CR_IGNORED(env), // temporary
	CR_MEMBER(openupval),
	CR_IGNORED(gclist), //probably unneeded
	CR_IGNORED(errorJmp),
	CR_MEMBER(errfunc),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(PostLoad)
))


CR_BIND_POOL(creg_LG, , allocProtector, freeProtector)
CR_REG_METADATA(creg_LG, (
	CR_MEMBER(l),
	CR_MEMBER(g)
))


template<typename T, typename C>
inline void SerializeCVector(creg::ISerializer* s, T** vecPtr, C count)
{
	std::unique_ptr<creg::IType> elemType = creg::DeduceType<T>::Get();
	T* vec;
	if (!(s->IsWriting())) {
		if constexpr (std::is_signed_v<C>) {
			if (count < 0)
				LuaCorrupt("negative Lua vector size");
		}
		const uint64_t ucount = uint64_t(count);
		CheckLuaVectorCount(ucount, sizeof(T), "Lua vector");
		vec = ucount == 0 ? nullptr : (T*) luaContext.alloc(size_t(ucount) * sizeof(T));
		if (ucount != 0 && vec == nullptr)
			throw std::runtime_error("Lua vector allocation failed");
		if (ucount != 0)
			std::memset(vec, 0, size_t(ucount) * sizeof(T));
		*vecPtr = vec;
	} else {
		vec = *vecPtr;
	}

	for (uint64_t i = 0; i < uint64_t(count); ++i) {
		elemType->Serialize(s, &vec[i]);
	}
}

template<typename T>
void SerializePtr(creg::ISerializer* s, T** t) {
	creg::ObjectPointerType<T> opt;
	opt.Serialize(s, t);
}

template<typename T>
void SerializeInstance(creg::ISerializer* s, T* t) {
	s->SerializeObjectInstance(t, t->GetClass());
}

void SerializeLightUserData(creg::ISerializer* s, void **p)
{
	if (!inClosure) {
		if (!s->IsWriting() && activeLuaLoadAllowlist != nullptr)
			LuaCorrupt("raw lightuserdata pointer in snapshot");
		s->SerializeInt(p, sizeof(*p));
		return;
	}
#ifndef UNIT_TEST
	enum DefType {
		DT_Feature,
		DT_Unit,
		DT_Weapon
	} defType = DT_Feature;

	int idx = 0;
	if (s->IsWriting()) {
		auto& fdVec = featureDefHandler->GetFeatureDefsVec();
		auto& udVec = unitDefHandler->GetUnitDefsVec();
		auto& wdVec = weaponDefHandler->GetWeaponDefsVec();
		if (*p >= fdVec.data() && *p < fdVec.data() + fdVec.size()) {
			idx = (int) ((const FeatureDef*) *p - fdVec.data());
			defType = DT_Feature;
		} else if (*p >= udVec.data() && *p < udVec.data() + udVec.size()){
			idx = (int) ((const UnitDef*) *p - udVec.data());
			defType = DT_Unit;
		} else if (*p >= wdVec.data() && *p < wdVec.data() + wdVec.size()) {
			idx = (int) ((const WeaponDef*) *p - wdVec.data());
			defType = DT_Weapon;
		} else {
			assert(false);
		}
	}
	s->SerializeInt(&idx, sizeof(idx));
	s->SerializeInt(&defType, sizeof(defType));
	if (!s->IsWriting()) {
		switch(defType) {
			case DT_Feature: {
				const auto& vec = featureDefHandler->GetFeatureDefsVec();
				if (idx < 0 || size_t(idx) >= vec.size())
					LuaCorrupt("featureDef lightuserdata index out of range");
				*p = (void *) featureDefHandler->GetFeatureDefByID(idx);
				break;
			}
			case DT_Unit: {
				const auto& vec = unitDefHandler->GetUnitDefsVec();
				if (idx < 0 || size_t(idx) >= vec.size())
					LuaCorrupt("unitDef lightuserdata index out of range");
				*p = (void *) unitDefHandler->GetUnitDefByID(idx);
				break;
			}
			case DT_Weapon: {
				const auto& vec = weaponDefHandler->GetWeaponDefsVec();
				if (idx < 0 || size_t(idx) >= vec.size())
					LuaCorrupt("weaponDef lightuserdata index out of range");
				*p = (void *) weaponDefHandler->GetWeaponDefByID(idx);
				break;
			}
			default: {
				LuaCorrupt("invalid lightuserdata definition type");
			} break;
		}
	}
#else
	if (!s->IsWriting())
		LuaCorrupt("lightuserdata unsupported in unit test snapshot");
#endif
}


void creg_TValue::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (!IsValidLuaValueTag(tt))
			LuaCorrupt("invalid value type " + IntToString(tt));
	}

	switch(tt) {
		case LUA_TNIL: { return; }
		case LUA_TBOOLEAN: { s->SerializeInt(&value.b, sizeof(value.b)); if (!s->IsWriting()) value.b = (value.b != 0); return; }
		case LUA_TLIGHTUSERDATA: { SerializeLightUserData(s, &value.p); return; } // No support for light user data atm
		case LUA_TNUMBER: { s->SerializeInt(&value.n, sizeof(value.n)); return; }
		case LUA_TSTRING: { SerializePtr(s, &value.gc); return; }
		case LUA_TTABLE: { SerializePtr(s, &value.gc); return; }
		case LUA_TFUNCTION: { SerializePtr(s, &value.gc); return; }
		case LUA_TUSERDATA: { SerializePtr(s, &value.gc); return; }
		case LUA_TTHREAD: { SerializePtr(s, &value.gc); return; }
		case LUA_TDEADKEY: { return; }
		default: {
			if (!s->IsWriting())
				LuaCorrupt("unknown value type " + IntToString(tt));
			assert(false);
			return;
		}
	}
}


void creg_Node::Serialize(creg::ISerializer* s)
{
	SerializeInstance(s, &i_key.tvk);
	SerializePtr(s, &i_key.nk.next);
}


void creg_Table::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (lsizenode >= 31)
			LuaCorrupt("table lsizenode out of range");
		if (sizearray < 0)
			LuaCorrupt("negative table array size");
	}
	int sizenode = twoto(lsizenode);
	if (!s->IsWriting())
		CheckLuaVectorCount(uint64_t(sizenode), sizeof(creg_Node), "table node");

	SerializeCVector(s, &array, sizearray);
	bool empty;
	creg_Node* dummy = GetDummyNode();
	if (s->IsWriting())
		empty = (node == dummy);

	s->SerializeInt(&empty, sizeof(empty));

	if (empty) {
		if (!s->IsWriting()) {
			node = dummy;
		} else {
			assert(node == dummy);
		}
	} else {
		SerializeCVector(s, &node, sizenode);
	}

	ptrdiff_t lastfreeOffset;
	if (s->IsWriting())
		lastfreeOffset = lastfree - node;

	s->SerializeInt(&lastfreeOffset, sizeof(lastfreeOffset));

	if (!s->IsWriting()) {
		if (lastfreeOffset < 0 || lastfreeOffset > sizenode)
			LuaCorrupt("table lastfree offset out of range");
		lastfree = node + lastfreeOffset;
	}
}

void creg_Table::PostLoad()
{
	if (tt != LUA_TTABLE)
		LuaCorrupt("table object has invalid type");

	// table may contain pointers as keys so will require reordering
	int sizenode = twoto(lsizenode);
	creg_Node* dummy = GetDummyNode();

	if (node != dummy) {
		if (node == nullptr && sizenode != 0)
			LuaCorrupt("null table node array");
		for (int i = 0; i < sizenode; ++i) {
			creg_Node* next = node[i].i_key.nk.next;
			if (next != nullptr && (next < node || next >= node + sizenode))
				LuaCorrupt("table node next pointer out of range");
			int tt = node[i].i_key.nk.tt;
			if (!IsValidLuaValueTag(tt))
				LuaCorrupt("invalid table key type " + IntToString(tt));

			int steps = 0;
			for (creg_Node* n = next; n != nullptr; n = n->i_key.nk.next) {
				if (++steps > sizenode || n < node || n >= node + sizenode)
					LuaCorrupt("cyclic or out-of-range table node chain");
			}
		}
	}

	bool reorder = false;
	for (int i = 0; i < sizenode; ++i) {
		int tt = node[i].i_key.nk.tt;
		if (tt != LUA_TNIL && tt != LUA_TBOOLEAN &&
		    tt != LUA_TNUMBER && tt != LUA_TSTRING &&
		    tt != LUA_TDEADKEY) {
			reorder = true;
			break;
		}
	}
	if (!reorder)
		return;

	lua_State* L = luaContext.GetMainthread();
	// see ltable.cpp
	lsizenode = 0;
	creg_Node* onode = node;
	node = GetDummyNode();
	lastfree = node;
	for (int i = 0; i < sizenode; ++i) {
		if (onode[i].i_val.tt != LUA_TNIL)
			setobjt2t(L, luaH_set(L, (Table*) this, (TValue*) &(onode[i].i_key.tvk)), (TValue*) &(onode[i].i_val));
	}
	luaContext.Getfrealloc()(luaContext.GetContext(), onode, sizenode * sizeof(Node), 0);
}


void creg_Proto::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (sizek < 0 || sizecode < 0 || sizep < 0 || sizelineinfo < 0 || sizelocvars < 0 || sizeupvalues < 0)
			LuaCorrupt("negative prototype field count");
		if (numparams > maxstacksize || maxstacksize > MAXSTACK || is_vararg > 7 || nups > LUAI_MAXUPVALUES || sizeupvalues > nups)
			LuaCorrupt("invalid prototype header fields");
		CheckLuaVectorCount(uint64_t(sizek), sizeof(TValue), "prototype constants");
		CheckLuaVectorCount(uint64_t(sizecode), sizeof(Instruction), "prototype code");
		CheckLuaVectorCount(uint64_t(sizep), sizeof(Proto*), "prototype children");
		CheckLuaVectorCount(uint64_t(sizelineinfo), sizeof(int), "prototype lineinfo");
		CheckLuaVectorCount(uint64_t(sizelocvars), sizeof(LocVar), "prototype locvars");
		CheckLuaVectorCount(uint64_t(sizeupvalues), sizeof(TString*), "prototype upvalue names");
	}

	SerializeCVector(s, &k,        sizek);
	SerializeCVector(s, &code,     sizecode);
	SerializeCVector(s, &p,        sizep);
	SerializeCVector(s, &lineinfo, sizelineinfo);
	SerializeCVector(s, &locvars,  sizelocvars);
	SerializeCVector(s, &upvalues, sizeupvalues);
}

void creg_Proto::PostLoad()
{
	if (tt != LUA_TPROTO)
		LuaCorrupt("prototype object has invalid type");
	if (sizecode < 0 || sizek < 0 || sizep < 0 || sizelineinfo < 0 || sizelocvars < 0 || sizeupvalues < 0)
		LuaCorrupt("negative prototype field count");
	if (numparams > maxstacksize || maxstacksize > MAXSTACK || is_vararg > 7 || nups > LUAI_MAXUPVALUES || sizeupvalues > nups)
		LuaCorrupt("invalid prototype header fields");
	if (sizecode > 0 && code == nullptr)
		LuaCorrupt("null prototype code");
	if (sizek > 0 && k == nullptr)
		LuaCorrupt("null prototype constants");
	if (sizep > 0 && p == nullptr)
		LuaCorrupt("null prototype children");
	if (sizelocvars > 0 && locvars == nullptr)
		LuaCorrupt("null prototype local variables");
	if (sizeupvalues > 0 && upvalues == nullptr)
		LuaCorrupt("null prototype upvalue names");

	for (int i = 0; i < sizek; ++i)
		if (k[i].tt != LUA_TNIL && k[i].tt != LUA_TBOOLEAN && k[i].tt != LUA_TNUMBER && k[i].tt != LUA_TSTRING)
			LuaCorrupt("invalid prototype constant type " + IntToString(k[i].tt));
	for (int i = 0; i < sizep; ++i)
		if (p[i] == nullptr)
			LuaCorrupt("null nested prototype");

	if (activeLuaLoadAllowlist != nullptr && !creg::ValidateLuaProtoForLoad(this, activeLuaLoadAllowlist))
		LuaCorrupt("Lua code does not match local trusted sources");
}


void creg_UpVal::Serialize(creg::ISerializer* s)
{
	bool closed;
	if (s->IsWriting())
		closed = (v == &u.value);

	s->SerializeInt(&closed, sizeof(closed));

	if (closed) {
		SerializeInstance(s, &u.value);
	} else {
		SerializePtr(s, &u.l.prev);
		SerializePtr(s, &u.l.next);
	}
}

void creg_UpVal::PostLoad()
{
	// note: global_State::uvhead is an embedded UpVal sentinel whose header
	// is not a real GC object and whose v pointer is explicitly nulled on save.
	if (tt == LUA_TUPVAL && v == nullptr)
		LuaCorrupt("upvalue has null value pointer");
}


void creg_TString::Serialize(creg::ISerializer* s)
{
	SerializePtr(s, &u.tsv.next);
	s->SerializeInt(&u.tsv.tt, sizeof(u.tsv.tt));
	s->SerializeInt(&u.tsv.marked, sizeof(u.tsv.marked));
	s->SerializeInt(&u.tsv.reserved, sizeof(u.tsv.reserved));
	s->SerializeInt(&u.tsv.len, sizeof(u.tsv.len));
	if (!s->IsWriting()) {
		if (u.tsv.tt != LUA_TSTRING)
			LuaCorrupt("string object has invalid type");
		if (u.tsv.len > MAX_LUA_STRING_LEN)
			LuaCorrupt("Lua string too long");
		const size_t allocSize = s->GetCurrentObjectSize();
		const size_t needed = sizeof(creg_TString) + u.tsv.len + 1;
		if (allocSize != 0 && allocSize < needed)
			LuaCorrupt("Lua string length exceeds allocation");
	}
	s->Serialize(this + 1, int(u.tsv.len));
	if (!s->IsWriting()) {
		((char *)(this+1))[u.tsv.len] = '\0';
		u.tsv.hash = lua_calchash(getstr(this), u.tsv.len);
	}
}


size_t creg_TString::GetSize()
{
	return sizeof(creg_TString) + u.tsv.len + 1;
}


void creg_CClosure::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (tt != LUA_TFUNCTION)
			LuaCorrupt("C closure has invalid type");
		if (isC != 1)
			LuaCorrupt("C closure has invalid C flag");
		const size_t allocSize = s->GetCurrentObjectSize();
		if (allocSize != 0 && allocSize < GetSize())
			LuaCorrupt("C closure upvalue count exceeds allocation");
		if (env == nullptr)
			LuaCorrupt("C closure has null environment");
	}

	const bool prevInClosure = inClosure;
	inClosure = true;
	for (unsigned i = 0; i < nupvalues; ++i) {
		SerializeInstance(s, &upvalue[i]);
	}
	inClosure = prevInClosure;

	creg::StringType sType;
	if (s->IsWriting()) {
		auto it = funcToName.find(f);
		if (it == funcToName.end()) {
			LOG_L(L_ERROR, "Function with address 0x%p not found during serialization", f);
			throw content_error("Function not registered for Lua serialization");
		}
		std::string name = it->second;
		sType.Serialize(s, &name);
	} else {
		std::string name;
		sType.Serialize(s, &name);
		auto it = nameToFunc.find(name);
		if (it == nameToFunc.end() || it->second == nullptr) {
			LOG_L(L_ERROR, "Function with name %s was not found during deserialization", name.c_str());
			throw content_error("Unknown C function \"" + name + "\" in Lua snapshot");
		}
		if (!creg::ValidateLuaCFunctionForLoad(it->second, activeLuaLoadAllowlist)) {
			LOG_L(L_ERROR, "C function with name %s is not reachable in the local synced Lua state", name.c_str());
			throw content_error("Disallowed C function \"" + name + "\" in Lua snapshot");
		}
		f = it->second;
	}
}


size_t creg_CClosure::GetSize()
{
	return sizeCclosure(nupvalues);
}


void creg_LClosure::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (isC != 0)
			LuaCorrupt("Lua closure has invalid C flag");
		if (nupvalues > LUAI_MAXUPVALUES)
			LuaCorrupt("Lua closure upvalue count out of range");
		const size_t allocSize = s->GetCurrentObjectSize();
		if (allocSize != 0 && allocSize < GetSize())
			LuaCorrupt("Lua closure upvalue count exceeds allocation");
		if (env == nullptr)
			LuaCorrupt("Lua closure has null environment");
	}

	for (unsigned i = 0; i < nupvalues; ++i) {
		SerializePtr(s, &upvals[i]);
	}
}

void creg_LClosure::PostLoad()
{
	if (tt != LUA_TFUNCTION)
		LuaCorrupt("Lua closure has invalid type");
	if (p == nullptr)
		LuaCorrupt("Lua closure has null prototype");
	if (p->tt != LUA_TPROTO)
		LuaCorrupt("Lua closure prototype has wrong type");
	if (nupvalues != p->nups)
		LuaCorrupt("Lua closure upvalue count does not match prototype");
	for (unsigned i = 0; i < nupvalues; ++i) {
		if (upvals[i] == nullptr)
			LuaCorrupt("Lua closure has null upvalue");
		if (upvals[i]->tt != LUA_TUPVAL)
			LuaCorrupt("Lua closure upvalue has wrong type");
	}
}


size_t creg_LClosure::GetSize()
{
	return sizeLclosure(nupvalues);
}


void creg_Udata::Serialize(creg::ISerializer* s)
{
	SerializePtr(s, &u.uv.next);
	s->SerializeInt(&u.uv.tt, sizeof(u.uv.tt));
	s->SerializeInt(&u.uv.marked, sizeof(u.uv.marked));
	SerializePtr(s, &u.uv.metatable);
	SerializePtr(s, &u.uv.env);
	s->SerializeInt(&u.uv.len, sizeof(u.uv.len));

	// currently we only support integer user data
	if (!s->IsWriting()) {
		if (u.uv.tt != LUA_TUSERDATA)
			LuaCorrupt("userdata object has invalid type");
		if (u.uv.len != sizeof(int))
			LuaCorrupt("unsupported userdata payload length");
		const size_t allocSize = s->GetCurrentObjectSize();
		if (allocSize != 0 && allocSize < GetSize())
			LuaCorrupt("userdata length exceeds allocation");
	}
	assert(u.uv.len == sizeof(int));
	s->SerializeInt((int *) (this + 1), sizeof(int));
}


size_t creg_Udata::GetSize()
{
	return sizeof(creg_Udata) + u.uv.len;
}


void creg_stringtable::Serialize(creg::ISerializer* s)
{
	if (!s->IsWriting()) {
		if (size <= 0 || size > MAX_LUA_VECTOR_COUNT)
			LuaCorrupt("invalid string table size");
		if (nuse < 0 || nuse > size)
			LuaCorrupt("invalid string table occupancy");
	}
	SerializeCVector(s, &hash, size);
}

inline creg_Proto* GetProtoFromCallInfo(CallInfo* ci)
{
	if (ci == nullptr || ci->func == nullptr || !ttisfunction(ci->func))
		return nullptr;
	const LClosure* cl = &ci->func->value.gc->cl.l;
	if (cl->isC || cl->p == nullptr || cl->p->tt != LUA_TPROTO)
		return nullptr;
	return const_cast<creg_Proto*>(reinterpret_cast<const creg_Proto*>(cl->p));
}

inline bool InstructionInCode(const Instruction* inst, CallInfo* ci)
{
	const creg_Proto* p = GetProtoFromCallInfo(ci);
	return (inst >= p->code) && (inst < (p->code + p->sizecode));
}

void creg_lua_State::Serialize(creg::ISerializer* s)
{
	ptrdiff_t ci_offset;
	ptrdiff_t base_offset;
	ptrdiff_t top_offset;
	ptrdiff_t savedpc_offset = 0;
	if (!s->IsWriting()) {
		if (stacksize <= EXTRA_STACK + 1 || stacksize > MAX_LUA_STACK_SIZE)
			LuaCorrupt("thread stack size out of range");
		if (size_ci <= 0 || size_ci > MAX_LUA_CI_SIZE)
			LuaCorrupt("thread callinfo size out of range");
		if (l_G == nullptr)
			LuaCorrupt("thread has null global state");
	}
	if (s->IsWriting()) {
		ci_offset = ci - base_ci;
		base_offset = base - stack;
		top_offset = top - stack;
		assert(end_ci == base_ci + size_ci - 1);
		assert(stack_last == stack + stacksize - EXTRA_STACK - 1);
		assert(ci_offset == 0 || InstructionInCode(savedpc, ci - 1));

		//assert(hook == nullptr);
		//assert(errorJmp == nullptr);

		if (ci_offset > 0) {
			savedpc_offset = (savedpc - GetProtoFromCallInfo(ci - 1)->code);
		}
	}

	s->SerializeInt(&ci_offset, sizeof(ci_offset));
	s->SerializeInt(&base_offset, sizeof(base_offset));
	s->SerializeInt(&top_offset, sizeof(top_offset));
	if (ci_offset > 0) {
		s->SerializeInt(&savedpc_offset, sizeof(savedpc_offset));
	}

	if (!s->IsWriting()) {
		if (ci_offset < 0 || ci_offset >= size_ci)
			LuaCorrupt("thread current callinfo offset out of range");
		if (base_offset < 0 || base_offset > stacksize || top_offset < base_offset || top_offset > stacksize)
			LuaCorrupt("thread stack offsets out of range");
		if (savedpc_offset < 0)
			LuaCorrupt("negative savedpc offset");

		base_ci = (CallInfo *) luaContext.alloc(size_ci * sizeof(*base_ci));
		if (base_ci == nullptr)
			throw std::runtime_error("Lua callinfo allocation failed");
		std::memset(base_ci, 0, size_ci * sizeof(*base_ci));
		ci = base_ci + ci_offset;
		end_ci = base_ci + size_ci - 1;

		stack = (StkId) luaContext.alloc(stacksize * sizeof(*stack));
		if (stack == nullptr)
			throw std::runtime_error("Lua stack allocation failed");
		std::memset(stack, 0, stacksize * sizeof(*stack));
		base = stack + base_offset;
		top = stack + top_offset;
		stack_last = stack + stacksize - EXTRA_STACK - 1;

		if (ci_offset > 0) {
			savedpc = (const Instruction *) savedpc_offset; // will be fixed in PostLoad
		}
	}

	for (StkId st = stack; st < top; ++st) {
		SerializeInstance(s, (creg_TValue*) st);
	}

	for (CallInfo *c = base_ci; c <= ci; ++c) {
		ptrdiff_t c_base_offset = 0;
		ptrdiff_t c_top_offset = 0;
		ptrdiff_t c_func_offset = 0;
		ptrdiff_t c_savedpc_offset = 0;
		if (s->IsWriting()) {
			c_base_offset = c->base - stack;
			c_top_offset = c->top - stack;
			c_func_offset = c->func - stack;
			if (c > base_ci && c < ci) {
				assert(InstructionInCode(c->savedpc, c));
				c_savedpc_offset = c->savedpc - GetProtoFromCallInfo(c)->code;
			}
		}
		s->SerializeInt(&c_base_offset, sizeof(c_base_offset));
		s->SerializeInt(&c_top_offset, sizeof(c_top_offset));
		s->SerializeInt(&c_func_offset, sizeof(c_func_offset));
		if (c > base_ci && c < ci) {
			s->SerializeInt(&c_savedpc_offset, sizeof(c_savedpc_offset));
		} else {
			c_savedpc_offset = 0;
		}
		s->SerializeInt(&c->nresults, sizeof(c->nresults));
		s->SerializeInt(&c->tailcalls, sizeof(c->tailcalls));
		if (!s->IsWriting()) {
			if (c_base_offset < 0 || c_base_offset > stacksize ||
			    c_top_offset < c_base_offset || c_top_offset > stacksize ||
			    c_func_offset < 0 || c_func_offset > c_base_offset)
				LuaCorrupt("thread callinfo stack offsets out of range");
			if (c_savedpc_offset < 0)
				LuaCorrupt("negative callinfo savedpc offset");
			if (c == base_ci) {
				// base_ci[0] is not initialized by Lua's stack_init; its
				// nresults/tailcalls fields are never meaningful.
				c->nresults = 0;
				c->tailcalls = 0;
			} else {
				if (c->nresults < LUA_MULTRET || c->nresults > MAX_LUA_STACK_SIZE)
					LuaCorrupt("thread callinfo result count out of range: " + IntToString(c->nresults));
				if (c->tailcalls < 0 || c->tailcalls > MAX_LUA_CI_SIZE)
					LuaCorrupt("thread callinfo tailcalls out of range");
			}

			c->base = stack + c_base_offset;
			c->top = stack + c_top_offset;
			c->func = stack + c_func_offset;
			c->savedpc = (const Instruction *) c_savedpc_offset; // will be fixed in PostLoad
		}
	}
}


void creg_lua_State::PostLoad()
{
	if (tt != LUA_TTHREAD)
		LuaCorrupt("thread object has invalid type");
	if (status > LUA_ERRERR)
		LuaCorrupt("thread has invalid status");
	if (allowhook > 1 || (hookmask & ~(LUA_MASKCALL | LUA_MASKRET | LUA_MASKLINE | LUA_MASKCOUNT)) != 0)
		LuaCorrupt("thread has invalid hook state");
	if (nCcalls > 100000 || baseCcalls > 100000)
		LuaCorrupt("thread call depth out of range");
	if (stack == nullptr || base_ci == nullptr)
		LuaCorrupt("thread has null stack or callinfo array");
	if (ci < base_ci || ci > end_ci)
		LuaCorrupt("thread current callinfo out of range");
	if (base < stack || top < base || top > stack + stacksize)
		LuaCorrupt("thread stack pointers out of range");

	for (CallInfo* c = base_ci; c <= ci; ++c) {
		if (c->func < stack || c->func >= stack + stacksize ||
		    c->base < stack || c->base > stack + stacksize ||
		    c->top < c->base || c->top > stack + stacksize)
			LuaCorrupt("callinfo stack pointers out of range");
		if (c != base_ci && !ttisfunction(c->func))
			LuaCorrupt("callinfo function slot is not a function");
	}

	if (base_ci == ci)
		return;

	for (CallInfo *c = base_ci + 1; c < ci; ++c) {
		creg_Proto* proto = GetProtoFromCallInfo(c);
		if (proto == nullptr || proto->code == nullptr || proto->sizecode <= 0)
			LuaCorrupt("callinfo has no valid Lua prototype");
		const ptrdiff_t c_savedpc_offset = * (const ptrdiff_t *) &c->savedpc;
		if (c_savedpc_offset < 0 || c_savedpc_offset >= proto->sizecode)
			LuaCorrupt("callinfo savedpc offset out of range");
		c->savedpc = proto->code + c_savedpc_offset;
	}

	creg_Proto* proto = GetProtoFromCallInfo(ci - 1);
	if (proto == nullptr || proto->code == nullptr || proto->sizecode <= 0)
		LuaCorrupt("current frame has no valid Lua prototype");
	const ptrdiff_t savedpc_offset = * (const ptrdiff_t *) &savedpc;
	if (savedpc_offset < 0 || savedpc_offset >= proto->sizecode)
		LuaCorrupt("current savedpc offset out of range");
	savedpc = proto->code + savedpc_offset;
}


void creg_global_State::Serialize(creg::ISerializer* s)
{
	if (s->IsWriting()) {
		assert(fopen_func  == nullptr);
		assert(popen_func  == nullptr);
		assert(pclose_func == nullptr);
		assert(system_func == nullptr);
		assert(remove_func == nullptr);
		assert(rename_func == nullptr);
		char pointsToRoot = sweepgc == &rootgc ? 1 : 0;
		s->SerializeInt(&pointsToRoot, sizeof(char));
		// if it doesn't point into rootgc, it must point to some valid GCObject's
		// 'next' field which is the exact address of the parent object, as it's
		// the first field
		if (sweepgc != &rootgc)
			SerializePtr(s, (creg_GCObject**) &sweepgc);
	} else {
		frealloc = luaContext.Getfrealloc();
		ud = luaContext.GetContext();
		panic = luaContext.GetPanic();

		buff.buffer = nullptr;
		buff.buffsize = 0;
		buff.n = 0;

		fopen_func  = nullptr;
		popen_func  = nullptr;
		pclose_func = nullptr;
		system_func = nullptr;
		remove_func = nullptr;
		rename_func = nullptr;
		char pointsToRoot;
		s->SerializeInt(&pointsToRoot, sizeof(char));
		if (pointsToRoot != 0 && pointsToRoot != 1)
			LuaCorrupt("invalid sweepgc root flag");
		if (pointsToRoot) {
			sweepgc = &rootgc;
		} else {
			SerializePtr(s, (creg_GCObject**) &sweepgc);
			if (sweepgc == nullptr)
				LuaCorrupt("null sweepgc pointer");
		}
	}
}

void creg_global_State::PostLoad()
{
	if (strt.size <= 0 || strt.size > MAX_LUA_VECTOR_COUNT || strt.hash == nullptr)
		LuaCorrupt("invalid string table");
	if (strt.nuse < 0 || strt.nuse > strt.size)
		LuaCorrupt("invalid string table occupancy");
	if (sweepstrgc < 0 || sweepstrgc > strt.size)
		LuaCorrupt("invalid string sweep index");
	if (mainthread == nullptr)
		LuaCorrupt("nullable mainthread in global state");

	// validate string hash chains (cycles would hang lookups/GC)
	std::unordered_set<const void*> visited;
	visited.reserve(size_t(strt.nuse) + 1);
	for (int i = 0; i < strt.size; ++i) {
		creg_GCObject* o = strt.hash[i];
		int chain = 0;
		while (o != nullptr) {
			if (++chain > strt.nuse + 1 || !visited.insert(o).second)
				LuaCorrupt("cyclic or oversized string hash chain");
			if (o->gch.tt != LUA_TSTRING)
				LuaCorrupt("non-string in string hash table");
			o = reinterpret_cast<creg_GCObject*>(o->gch.next);
		}
	}

	// validate rootgc chain for cycles (GC would never terminate)
	{
		std::unordered_set<const void*> gcSeen;
		creg_GCObject* o = rootgc;
		size_t count = 0;
		while (o != nullptr) {
			if (++count > MAX_LUA_VECTOR_COUNT || !gcSeen.insert(o).second)
				LuaCorrupt("cyclic or oversized GC object list");
			o = reinterpret_cast<creg_GCObject*>(o->gch.next);
		}
	}

	if (l_registry.tt != LUA_TTABLE)
		LuaCorrupt("global registry is not a table");
}


namespace creg {

void SerializeLuaState(creg::ISerializer* s, lua_State** L)
{
	creg_LG* clg;
	if (s->IsWriting()) {
		assert(*L != nullptr);
		clg = (creg_LG*) *L;
		// a garbage pointer that needs fixing
		clg->g.uvhead.next = nullptr;
		clg->g.uvhead.v = nullptr;
	} else {
		assert(*L == nullptr);
		clg = (creg_LG*) luaContext.alloc(sizeof(creg_LG));
		*L = (lua_State*) &(clg->l);
		luaContext.SetMainthread(*L);
	}

	SerializeInstance(s, clg);
}

void SerializeLuaThread(creg::ISerializer* s, lua_State** L)
{
	s->SerializeObjectPtr((void**)(L), creg_lua_State::StaticClass());
}

void RegisterCFunction(const char* name, lua_CFunction f)
{
	assert((nameToFunc.find(std::string(name)) == nameToFunc.end()) || (nameToFunc[name] == f));
	nameToFunc[name] = f;

	// if the function is already registered under a different name, that's no problem, pick the
	// shorter one
	if (funcToName.find(f) == funcToName.end() || funcToName[f].size() > strlen(name))
		funcToName[f] = name;
}

constexpr int MAX_REC_DEPTH = 7;

void RecursiveAutoRegisterFunction(const std::string& handle, lua_State* L, int depth);
void RecursiveAutoRegisterTable(const std::string& handle, lua_State* L, int depth);


void RecursiveAutoRegisterFunction(const std::string& handle, lua_State* L, int depth)
{
	if (depth > MAX_REC_DEPTH)
		return;

	RegisterCFunction(handle.c_str(), lua_tocfunction(L,-1));
	for (int upval = 1; lua_getupvalue(L, -1, upval) != nullptr; ++upval, lua_pop(L,1)) {
		const std::string newHandle = handle + "::" + IntToString(upval);
		if (lua_iscfunction(L, -1)) {
			RecursiveAutoRegisterFunction(newHandle, L, depth + 1);
		} else if (lua_istable(L, -1)) {
			RecursiveAutoRegisterTable(newHandle, L, depth + 1);
		}
	}

}


void RecursiveAutoRegisterTable(const std::string& handle, lua_State* L, int depth)
{
	if (depth > MAX_REC_DEPTH)
		return;

	for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1)) {
		const std::string key = lua_israwstring(L, -2) ? lua_tostring(L,-2) : IntToString(lua_toint(L,-2));
		if (lua_iscfunction(L, -1)) {
			RecursiveAutoRegisterFunction(handle + key, L, depth + 1);
		} else if (lua_istable(L, -1)) {
			if (key == std::string("_G") && depth > 1)
				continue;

			RecursiveAutoRegisterTable(handle + key + ".", L, depth + 1);
		}

		{ // handle metatables
			int ret = lua_getmetatable(L, -1);
			if (ret == 0)
				continue;
			RecursiveAutoRegisterTable(handle + key + ".__mt.", L, depth + 1);
			lua_pop(L, 1);
		}
	}
}

void AutoRegisterCFunctions(const std::string& handle, lua_State* L)
{
#ifndef UNIT_TEST
	ScopedOnceTimer timer("creg::AutoRegisterCFunctions(" + handle + ")");
#endif
	lua_pushvalue(L,LUA_GLOBALSINDEX);
	RecursiveAutoRegisterTable(handle, L, 0);
	lua_pop(L, 1);
	lua_getregistry(L);
	RecursiveAutoRegisterTable(handle, L, 0);
	lua_pop(L, 1);
}

void UnregisterAllCFunctions() {
	funcToName.clear();
	nameToFunc.clear();
}

void CopyLuaContext(lua_State* L)
{
	luaContext.SetContext(G(L)->ud, G(L)->frealloc, G(L)->panic);
}
}
