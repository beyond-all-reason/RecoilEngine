/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef COB_THREAD_H
#define COB_THREAD_H

#include <string>
#include <array>

#include "CobInstance.h"
#include "CobThreadID.h"
#include "Lua/LuaRules.h"

class CCobFile;
class CCobInstance;

class CCobStackGuard
{
public:
	CCobStackGuard(std::vector<int>* dataStack, int  nArgs) : data(dataStack), nArgs(nArgs)
	{ }

	~CCobStackGuard() {
		const int size = GetSize();
		if (nArgs >= size) {
			data->clear();
		} else {
			data->resize(size - nArgs);
		}
	}

	int GetSize() {
		return static_cast<int>(data->size());
	}

	std::vector<int>* data;
	int nArgs;
};

class CCobThread
{
	CR_DECLARE_STRUCT(CCobThread)
	CR_DECLARE_SUB(CallInfo)

public:
	// default and copy-ctor are creg only
	CCobThread() {}

	CCobThread(CCobInstance* _cobInst);
	CCobThread(CCobThread&& t) { *this = std::move(t); }
	CCobThread(const CCobThread& t) { *this = t; }

	~CCobThread();

	CCobThread& operator = (CCobThread&& t);
	CCobThread& operator = (const CCobThread& t);

	enum State {Init, Sleep, Run, Dead, WaitTurn, WaitMove, WaitScale};

	/**
	 * Returns false if this thread is dead and needs to be killed.
	 */
	bool Tick();
	/**
	 * This function sets the thread in motion. Should only be called once.
	 * If schedule is false the thread is not added to the scheduler, and thus
	 * it is expected that the starter is responsible for ticking it.
	 */
	void Start(int functionId, int sigMask, const std::array<int, 1 + MAX_COB_ARGS>& args, bool schedule);
	void Stop();

	void SetID(CobThreadID threadID, int threadSeq) { id = threadID; seq = threadSeq; }
	void SetState(State s) { state = s; }

	/**
	 * Sets a callback that will be called when the thread dies.
	 * There can be only one.
	 */
	void SetCallback(CCobInstance::ThreadCallbackType cb, int cbp) {
		cbType = cb;
		cbParam = cbp;
	}
	void MakeGarbage() {
		cobInst = nullptr;
		cobFile = nullptr;
	}


	/**
	 * @brief Checks whether the stack has at least size items.
	 * @returns min(size, stack.size())
	 */
	int CheckStack(unsigned int size, bool warn);
	void InitStack(unsigned int n, CCobThread* t);

	/**
	 * Shows an errormessage which includes the current state of the script
	 * interpreter.
	 */
	void ShowError(const char* msg);
	void AnimFinished(CUnitScript::AnimType type, int piece, int axis);

	const std::string& GetName();

	CobThreadID GetID() const { return id; }
	int GetSeq() const { return seq; }
	int GetStackVal(int pos) const { return dataStack[pos]; }
	int GetWakeTime() const { return wakeTime; }
	int GetRetCode() const { return retCode; }
	int GetSignalMask() const { return signalMask; }
	State GetState() const { return state; }

	bool Reschedule(CUnitScript::AnimType type) const {
		return ((state == WaitMove && type == CCobInstance::AMove) || (state == WaitTurn && type == CCobInstance::ATurn) || (state == WaitScale && type == CCobInstance::AScale));
	}

	bool IsDead() const { return (state == Dead); }
	bool IsGarbage() const { return (cobInst == nullptr); }
	bool IsWaiting() const { return (waitAxis != -1); }

	// script instance that owns this thread
	CCobInstance* cobInst = nullptr;
	CCobFile* cobFile = nullptr;

protected:
	struct CallInfo {
		CR_DECLARE_STRUCT(CallInfo)
		int functionId = -1;
		int returnAddr = -1;
		int stackTop = -1;
	};

	void LuaCall();
	void DeferredCall(bool synced);

	void PushCallStack(CallInfo v) { callStack.push_back(v); }
	void PushDataStack(int v) { dataStack.push_back(v); }
	CallInfo& PushCallStackRef() { return callStack.emplace_back(); }

	int LocalFunctionID() const { return callStack.back().functionId; }
	int LocalReturnAddr() const { return callStack.back().returnAddr; }
	int LocalStackFrame() const { return callStack.back().stackTop; }

	int PopDataStack() {
		if (dataStack.empty()) {
			return 0;
		}
		int ret = dataStack.back();
		dataStack.pop_back();
		return ret;
	}

protected:
	CobThreadID id;
	// creation order, which slot ids do not keep. Orders sleepers and spots stale sleep entries
	int seq = -1;
	int pc = 0;

	int wakeTime = 0;
	int paramCount = 0;
	int retCode = -1;
	int cbParam = 0;
	int signalMask = 0;

	int waitAxis = -1;
	int waitPiece = -1;

	int errorCounter = 100;

	int luaArgs[MAX_LUA_COB_ARGS] = {0};


	std::vector<CallInfo> callStack;
	std::vector<int> dataStack;
	// std::vector<int> execTrace;

	State state = Init;

	CCobInstance::ThreadCallbackType cbType = CCobInstance::CBNone;

	// Hold references to the stacks from destructed threads working as a
	// memory pool to speed up thread creation.
	static std::vector<decltype(dataStack)> freeDataStacks;
	static std::vector<decltype(callStack)> freeCallStacks;
};

#endif // COB_THREAD_H
