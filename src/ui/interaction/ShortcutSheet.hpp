#pragma once

#include "Shortcuts.hpp"

#include <string>
#include <vector>

/// What the shortcut sheet shows and where each group goes, without drawing, so it is unit tested.
namespace tessera::shortcutSheet {

/// One piece of a row's keys: a key cap ("Ctrl", "Z"), or plain words between caps ("or", "drag").
struct Token {
    std::string text;
    bool cap = true;
};

/// One row: what the keys do, where they work when that is one pane only, and the keys.
struct Row {
    std::string label;
    std::string where;
    std::vector<Token> keys;
};

/// Rows that belong together, under one heading. A block is never split over two columns.
struct Block {
    std::string title;
    std::vector<Row> rows;
};

/// Every shortcut, in groups that are always in the same order. Keys that are a pair (left and right, up and down)
/// share a row.
std::vector<Block> blocks();

/// The sheet's sizes at scale 1.
struct Metrics {
    float column = 354, gap = 30; // a column, and the room between two
    float heading = 30, row = 25, blockGap = 16;
    float height(const Block& block) const { return heading + row * float(block.rows.size()) + blockGap; }
};

/// Where the blocks go: how many columns, the column of each block, and how much bigger than usual it is all drawn.
struct Layout {
    int columns = 1;
    float scale = 1;
    float height = 0; // of the tallest column, at this scale; more than the room means it scrolls
    std::vector<int> column;
};

/// Fits the blocks in `width` by `height`: the biggest text with which everything shows at once, in as few columns as
/// that takes. When even the smallest is too tall, as many columns as fit side by side, and the sheet scrolls.
Layout layout(const std::vector<Block>& blocks, float width, float height);

} // namespace tessera::shortcutSheet
