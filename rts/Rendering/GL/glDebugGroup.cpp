#include "glDebugGroup.hpp"

#include <cstring>

#include "myGL.h"
#include "glDebugGroupTimers.h"
#include "System/Misc/TracyGpu.h"

static void PushGroup(uint32_t id, const char* message)
{
	// not -1, Mesa's threaded GL (glthread) waits for its worker thread when it has to find the length
	glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, id, static_cast<GLsizei>(strlen(message)), message);
}

GL::DebugGroupImpl::DebugGroupImpl(uint32_t id, const char* messsage)
{
	PushGroup(id, messsage);
}

GL::DebugGroupImpl::~DebugGroupImpl()
{
	glPopDebugGroup();
}

namespace GL {
	// A debug group that is also GPU-timed (GLDebugGroupTimers config), see glDebugGroupTimers.h
	class DebugGroupTimedImpl final : public DebugGroup {
	public:
		DebugGroupTimedImpl(uint32_t id, const char* message, bool glGroup)
			: glGroup(glGroup)
		{
			DebugGroupTimers::Begin(message);
			if (glGroup)
				PushGroup(id, message);
		}
		~DebugGroupTimedImpl() override final
		{
			if (glGroup)
				glPopDebugGroup();
			DebugGroupTimers::End();
		}
	private:
		bool glGroup;
	};
}

#ifdef TRACY_ENABLE
namespace GL {
	// A debug group that is also a Tracy GPU zone of the same name. Lives here so that
	// the header, which myGL.h drags into targets without Tracy, stays free of it.
	class DebugGroupTracyImpl final : public DebugGroup {
	public:
		DebugGroupTracyImpl(uint32_t id, const char* message, bool glGroup)
			: glGroup(glGroup)
			, gpuZone(static_cast<uint32_t>(__LINE__), __FILE__, strlen(__FILE__), __func__, strlen(__func__), message, strlen(message), true)
		{
			if (glGroup)
				PushGroup(id, message);
		}
		~DebugGroupTracyImpl() override final
		{
			if (glGroup)
				glPopDebugGroup();
		}
	private:
		bool glGroup;
		tracy::GpuCtxScope gpuZone;
	};
}
#endif

std::unique_ptr<GL::DebugGroup> GL::DebugGroup::GetScoped(uint32_t id, const char* messsage)
{
	if (DebugGroupTimers::Enabled())
		return std::make_unique<GL::DebugGroupTimedImpl>(id, messsage, GLAD_GL_KHR_debug);

#ifdef TRACY_ENABLE
	if (TracyGpu::ready)
		return std::make_unique<GL::DebugGroupTracyImpl>(id, messsage, GLAD_GL_KHR_debug);
#endif

	if (GLAD_GL_KHR_debug)
		return std::make_unique<GL::DebugGroupImpl>(id, messsage);
	else
		return std::make_unique<GL::DebugGroupNoop>(id, messsage);
}
