#include "test_support.h"

int main() {
    fini::State state(fini::writeDocument);
    requireValid(!state.hasSection("A"), "Uninitialized section");
    requireValid(!state.hasItem("A", "B"), "Uninitialized item");
    requireValid(state.save().empty(), "Uninitialized save");
    state.assign("Section", "Item", "你好 🌍");
    requireValid(state.get("section", "ITEM") == "你好 🌍", "INI case/UTF8");
    requireValid(state.modified, "Set modified");
    state.assign("Section", "float", "-15.2");
    requireValid(std::abs(state.number("SECTION", "float") + 15.2) < 0.00001, "Float");
    state.assign("Section", "text", "nonnumeric");
    requireValid(state.number("Section", "text") == 0, "Nonnumeric");
    requireValid(state.number("missing", "none") == 0, "Missing number");
    state.copySection("Section", "Copy", false);
    requireValid(state.get("Copy", "Item") == "你好 🌍", "Copy");
    state.erase("Copy", "Item");
    requireValid(!state.hasItem("Copy", "Item"), "Delete item");
    state.erase("Copy", "");
    requireValid(!state.hasSection("Copy"), "Delete section");
    auto snapshot = state.names();
    state.release();
    requireValid(!snapshot.empty(), "Owned iteration snapshot");
    auto original = std::string("[Mixed]\r\nvalue = 中文 😀\r\nnum=1.00000\r\n");
    state.load(original);

    state.copySection("Mixed", "Mixed", false);
    requireValid(!state.modified, "Copy to self leaves the document clean");

    state.copySection("Mixed", "mixed", true);
    requireValid(!state.modified && state.get("Mixed", "value") == "中文 😀", "Case-only move keeps source");

    fini::State other(fini::writeDocument);
    other.load(state.save());
    requireValid(other.get("mixed", "VALUE") == "中文 😀", "Save/load");
    state.localizeFrom("[zh]\n中文 😀 = 本地文本\n");
    state.language = "zh";
    requireValid(state.get("mixed", "value") == "本地文本", "Localization");
    state.language = "missing";
    requireValid(state.get("mixed", "value") == "中文 😀", "Localization fallback");
}
