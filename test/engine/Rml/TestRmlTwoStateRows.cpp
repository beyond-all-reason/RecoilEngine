/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// Regression test for #3715: a data-for row created during context Update() must keep its
// inline onclick while two Lua states (e.g. LuaMenu and LuaUI) have RmlUi bindings.
// Based on the repro by gajop (https://github.com/gajop/bar-spring/commit/19b6a6ba62128cd23a61483b3abe1e5a4b0feab1).

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include <RmlUi/Core.h>
#include <sol2/sol.hpp>

#include "Rml/Backends/RmlUi_SystemInterface.h"
#include "Rml/SolLua/RmlSolLua.h"
#include "Rml/SolLua/plugin/SolLuaPlugin.h"

// The backend (GL, input, ...) is not part of this test: stub what the SolLua bindings call.
namespace RmlGui
{
	std::vector<Rml::Context*> markedForRemoval;
	void MarkContextForRemoval(Rml::Context* context) { markedForRemoval.push_back(context); }
	void SetDebugContext(Rml::Context*) {}
	Rml::Context* GetOrCreateContext(const std::string& name)
	{
		if (auto* context = Rml::GetContext(name); context != nullptr)
			return context;
		return Rml::CreateContext(name, {1024, 768});
	}
	Rml::Context* GetContext(const std::string& name) { return Rml::GetContext(name); }
	bool LoadFontFace(const Rml::String& path, bool fallback, Rml::Style::FontWeight weight, int faceIndex)
	{
		return Rml::LoadFontFace(path, fallback, weight, faceIndex);
	}
	void BeginFrame() {}
	void PresentFrame() {}
	void SetMouseCursorAlias(std::string, std::string) {}
}

void AddPendingDelete(Rml::ElementPtr) {}

std::vector<std::string> RmlSystemInterface::GetDocumentPathRequests(const Rml::String&) { return {}; }
void RmlSystemInterface::ClearDocumentPathRequests(const Rml::String&) {}

namespace
{
	class NullRenderInterface final : public Rml::RenderInterface
	{
	public:
		Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override { return {}; }
		void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override {}
		void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
		Rml::TextureHandle LoadTexture(Rml::Vector2i& dims, const Rml::String&) override { dims = {}; return {}; }
		Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override { return {}; }
		void ReleaseTexture(Rml::TextureHandle) override {}
		void EnableScissorRegion(bool) override {}
		void SetScissorRegion(Rml::Rectanglei) override {}
	};

	const char* DOCUMENT =
		"<rml><head/><body data-model='list'><div id='rows'>"
		"<button data-for='row : rows' onclick='_G.hits = _G.hits + 1'>Row</button>"
		"</div></body></rml>";

	// The LuaUI-like state loads a document whose data-for list starts empty.
	// The menu-like state is only bound (bindMenu) so that two plugins exist.
	struct Fixture
	{
		NullRenderInterface renderer;
		sol::state menu, ui;
		Rml::SolLua::SolLuaPlugin* menuPlugin = nullptr;
		Rml::SolLua::SolLuaPlugin* uiPlugin = nullptr;
		Rml::Context* context = nullptr;
		Rml::Element* rows = nullptr;
		std::filesystem::path file;

		explicit Fixture(bool bindMenu)
		{
			Rml::SetRenderInterface(&renderer);
			REQUIRE(Rml::Initialise());
			menu.open_libraries(sol::lib::base);
			ui.open_libraries(sol::lib::base);
			sol::state_view m(menu), u(ui);
			if (bindMenu)
				menuPlugin = Rml::SolLua::Initialise(&m, "rmlDocumentId");
			uiPlugin = Rml::SolLua::Initialise(&u, "rmlDocumentId");

			file = std::filesystem::temp_directory_path() / "rml-two-state-rows.rml";
			std::ofstream(file) << DOCUMENT;
			ui["documentPath"] = file.string();
			const auto r = ui.safe_script(
				"hits = 0\n"
				"context = RmlUi.CreateContext('rows')\n"
				"model = context:OpenDataModel('list', { rows = {} })\n"
				"document = context:LoadDocument(documentPath, nil)\n"
				"assert(document ~= nil)\n");
			REQUIRE(r.valid());
			context = ui["context"].get<Rml::Context*>();
			REQUIRE(context != nullptr);
			rows = context->GetDocument(0)->GetElementById("rows");
			REQUIRE(rows != nullptr);
		}

		~Fixture()
		{
			Rml::Shutdown();
			std::error_code ec;
			std::filesystem::remove(file, ec);
		}

		enum class UpdateWith { Plain, OwnerScope, EngineEntryPoint };

		// Grows the list from Lua, then lets RmlUi build the row the way the engine backend does:
		// an Update() with no Lua call on the stack.
		int AddRowAndClick(UpdateWith how)
		{
			REQUIRE(ui.safe_script("model.rows = { 'first' }").valid());
			switch (how) {
				case UpdateWith::Plain:
					context->Update();
					break;
				case UpdateWith::OwnerScope: {
					Rml::SolLua::SolLuaPlugin::ScopedActive active(uiPlugin);
					context->Update();
				} break;
				case UpdateWith::EngineEntryPoint:
					// what RmlGui::Update() and the Lua Context:Update binding call
					Rml::SolLua::SolLuaPlugin::UpdateContext(context);
					break;
			}
			REQUIRE(rows->GetNumChildren() == 2); // new row + hidden data-for template
			Rml::Element* row = rows->GetChild(0);
			REQUIRE(row->GetTagName() == "button");
			REQUIRE_FALSE(row->HasAttribute("data-for"));
			row->DispatchEvent("click", {});
			return ui["hits"].get<int>();
		}
	};
}

TEST_CASE("One Lua state: a row added by data-for keeps its onclick")
{
	Fixture f(false);
	CHECK(f.AddRowAndClick(Fixture::UpdateWith::Plain) == 1);
}

TEST_CASE("Two Lua states, engine entry point: a row added by data-for keeps its onclick")
{
	Fixture f(true);
	CHECK(f.AddRowAndClick(Fixture::UpdateWith::EngineEntryPoint) == 1);
}

TEST_CASE("Two Lua states, Update scoped to the context's plugin: a row added by data-for keeps its onclick")
{
	Fixture f(true);
	CHECK(f.AddRowAndClick(Fixture::UpdateWith::OwnerScope) == 1);
}

// LuaMenu and LuaUI both create a context called "shared". RmlUi's context names are global, so
// the second state used to get the first one's context, and removing one state took the other's
// context down with it (the crash on returning to the menu).
TEST_CASE("Two Lua states creating the same context name get their own context; removing one leaves the other")
{
	NullRenderInterface renderer;
	Rml::SetRenderInterface(&renderer);
	REQUIRE(Rml::Initialise());

	{
		sol::state a, b;
		a.open_libraries(sol::lib::base);
		b.open_libraries(sol::lib::base);
		sol::state_view av(a), bv(b);
		auto* pluginA = Rml::SolLua::Initialise(&av, "rmlDocumentId");
		Rml::SolLua::Initialise(&bv, "rmlDocumentId");

		REQUIRE(a.safe_script("context = RmlUi.CreateContext('shared')").valid());
		REQUIRE(b.safe_script("context = RmlUi.CreateContext('shared')").valid());
		auto* contextA = a["context"].get<Rml::Context*>();
		auto* contextB = b["context"].get<Rml::Context*>();
		REQUIRE(contextA != nullptr);
		REQUIRE(contextB != nullptr);
		CHECK(contextA != contextB);

		// each state still sees its own name, and finds its own context by it. Looking up a name
		// must not create anything (GetContext once ran the CreateContext code).
		const std::string lookup = "name = context.name; found = RmlUi.GetContext('shared'); missing = RmlUi.GetContext('nope')";
		REQUIRE(a.safe_script(lookup).valid());
		REQUIRE(b.safe_script(lookup).valid());
		CHECK(a["name"].get<std::string>() == "shared");
		CHECK(b["name"].get<std::string>() == "shared");
		CHECK(a["found"].get<Rml::Context*>() == contextA);
		CHECK(b["found"].get<Rml::Context*>() == contextB);
		CHECK(a["missing"].get<Rml::Context*>() == nullptr);
		CHECK(pluginA->GetContexts().size() == 1);

		// creating the same name again returns the same context and lists it once
		REQUIRE(a.safe_script("again = RmlUi.CreateContext('shared')").valid());
		CHECK(a["again"].get<Rml::Context*>() == contextA);
		CHECK(pluginA->GetContexts().size() == 1);

		// state A shuts down: only its context goes
		RmlGui::markedForRemoval.clear();
		pluginA->RemoveLuaItems();
		REQUIRE(RmlGui::markedForRemoval.size() == 1);
		CHECK(RmlGui::markedForRemoval.front() == contextA);
		CHECK(Rml::GetContext(contextB->GetName()) == contextB);
	}

	Rml::Shutdown();
}
