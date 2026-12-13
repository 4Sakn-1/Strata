#include "TestUtils.h"

#include <Strata/Core/LayerStack.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace Strata;

namespace {

	// Records its lifecycle into a shared journal.
	class JournalLayer : public Layer
	{
	public:
		JournalLayer(const std::string& name, std::vector<std::string>& journal)
			: Layer(name), m_Journal(journal)
		{
		}

		~JournalLayer() override
		{
			m_Journal.push_back("delete " + GetName());
		}

		void OnDetach() override
		{
			m_Journal.push_back("detach " + GetName());
		}
	private:
		std::vector<std::string>& m_Journal;
	};

	std::vector<std::string> Names(const LayerStack& stack)
	{
		std::vector<std::string> names;
		for (const Layer* layer : stack)
			names.push_back(layer->GetName());
		return names;
	}

}

TEST_CASE("LayerStack keeps overlays above layers", "[core][layers]")
{
	std::vector<std::string> journal;
	LayerStack stack;

	stack.PushLayer(new JournalLayer("Game", journal));
	stack.PushOverlay(new JournalLayer("UI", journal));
	stack.PushLayer(new JournalLayer("Debug", journal));
	stack.PushOverlay(new JournalLayer("Console", journal));

	CHECK(stack.Size() == 4);
	CHECK(Names(stack) == std::vector<std::string>{ "Game", "Debug", "UI", "Console" });

	// Events travel in reverse order: the topmost overlay sees them first.
	std::vector<std::string> reversed;
	for (auto it = stack.rbegin(); it != stack.rend(); ++it)
		reversed.push_back((*it)->GetName());
	CHECK(reversed == std::vector<std::string>{ "Console", "UI", "Debug", "Game" });
}

TEST_CASE("LayerStack pops layers without deleting them", "[core][layers]")
{
	std::vector<std::string> journal;
	LayerStack stack;

	Layer* game = new JournalLayer("Game", journal);
	Layer* debug = new JournalLayer("Debug", journal);
	Layer* ui = new JournalLayer("UI", journal);
	stack.PushLayer(game);
	stack.PushLayer(debug);
	stack.PushOverlay(ui);

	CHECK(stack.PopLayer(game));
	CHECK(Names(stack) == std::vector<std::string>{ "Debug", "UI" });
	CHECK(journal == std::vector<std::string>{ "detach Game" });

	// A layer pushed after a pop still lands below the overlays.
	stack.PushLayer(new JournalLayer("Late", journal));
	CHECK(Names(stack) == std::vector<std::string>{ "Debug", "Late", "UI" });

	// Popping with the wrong function, or something that is not in the stack, does nothing.
	CHECK_FALSE(stack.PopOverlay(debug));
	CHECK_FALSE(stack.PopLayer(ui));
	CHECK_FALSE(stack.PopLayer(game));
	CHECK(stack.Size() == 3);
	CHECK(journal.size() == 1);

	CHECK(stack.PopOverlay(ui));
	CHECK(Names(stack) == std::vector<std::string>{ "Debug", "Late" });
	CHECK(journal == std::vector<std::string>{ "detach Game", "detach UI" });

	// Popped layers belong to the caller again.
	delete game;
	delete ui;
}

TEST_CASE("LayerStack detaches and deletes its layers top-down", "[core][layers]")
{
	std::vector<std::string> journal;

	SECTION("when cleared")
	{
		LayerStack stack;
		stack.PushLayer(new JournalLayer("Game", journal));
		stack.PushOverlay(new JournalLayer("UI", journal));
		stack.PushLayer(new JournalLayer("Debug", journal));

		stack.Clear();
		CHECK(stack.Size() == 0);

		// The stack is reusable after Clear.
		stack.PushOverlay(new JournalLayer("Overlay", journal));
		stack.PushLayer(new JournalLayer("Layer", journal));
		CHECK(Names(stack) == std::vector<std::string>{ "Layer", "Overlay" });
		journal.clear();
	}

	SECTION("when destroyed")
	{
		{
			LayerStack stack;
			stack.PushLayer(new JournalLayer("Game", journal));
			stack.PushOverlay(new JournalLayer("UI", journal));
			stack.PushLayer(new JournalLayer("Debug", journal));
		}

		CHECK(journal == std::vector<std::string>{
			"detach UI", "delete UI",
			"detach Debug", "delete Debug",
			"detach Game", "delete Game" });
	}
}
