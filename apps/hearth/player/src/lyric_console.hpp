#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "iclforge/sink/lyric_frame.hpp"

// The words of the song that is playing, as a console shows them (docs/hearth/player.md): from the
// frame the sink works out for a screen (iclforge/sink/lyric_frame.hpp), either each line as it is
// sung, for a log, or a few rows drawn over themselves, for a person singing from them.

namespace iclforge::inline v1::hearth::player {

// Each line once, when it begins.
class LyricLines {
   public:
    // What to print for `frame`: the song's name when it changes, and the line that has begun, with
    // the singer's name for a duet. Empty when nothing has changed since the last call.
    [[nodiscard]] std::vector<std::string> next(const sink::LyricFrame& frame);

   private:
    std::optional<std::string> song_;
    std::size_t line_number_ = 0;
    std::int64_t position_ms_ = 0;
};

// The rows of the live view: the song and the time, the line before, the line being sung with the
// words already sung set apart, and the lines that follow. `columns` is the most characters a row
// may have, so that none wraps; the escape sequences that set the colours are not counted. Empty
// when there are no words to show.
[[nodiscard]] std::vector<std::string> lyric_rows(const sink::LyricFrame& frame,
                                                  std::size_t columns);

}  // namespace iclforge::hearth::player
