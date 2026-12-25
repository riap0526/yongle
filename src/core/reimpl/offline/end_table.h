// The combinations of a function's end values (offline.cpp, PrepareEnds): rows of 32-bit values, kept in little memory
// and in small pieces, because the program's address space is short and what is left of it is in pieces. A function of
// eleven arguments has about a million rows; a vector for each, or all of them in one block, does not fit.
//
// Each column's values are listed first (Values); a row then holds each value's place in its column's sorted list, two
// bytes. The places are in the order of the values, so sorting the rows by them sorts them by the values.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <vector>

namespace core::reimpl::offline {

class EndTable {
public:
    static constexpr std::size_t kPieceRows = 4096;
    static constexpr std::size_t kMostValues = 65536; // of one column

    void Start(int columns)
    {
        columns_ = static_cast<std::size_t>(columns);
        values_.assign(columns_, {});
        pieces_.clear();
        rows_ = 0;
        bad_ = false;
    }

    // The values a column may hold, before the first row.
    void Values(int column, const std::vector<std::int32_t> &values)
    {
        auto &all = values_[static_cast<std::size_t>(column)];
        all.insert(all.end(), values.begin(), values.end());
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        bad_ = bad_ || rows_ != 0 || all.size() > kMostValues;
    }

    // A row (one value for each column). A value not listed for its column makes the table bad: it is never left out
    // in silence.
    void Add(const std::vector<std::int32_t> &row)
    {
        if (bad_ || row.size() != columns_) {
            bad_ = true;
            return;
        }
        if (rows_ % kPieceRows == 0) {
            pieces_.push_back(std::make_unique<std::uint16_t[]>(kPieceRows * columns_));
        }
        std::uint16_t *to = Row(rows_);
        for (std::size_t c = 0; c < columns_; ++c) {
            const auto &all = values_[c];
            const auto at = std::lower_bound(all.begin(), all.end(), row[c]);
            if (at == all.end() || *at != row[c]) {
                bad_ = true;
                return;
            }
            to[c] = static_cast<std::uint16_t>(at - all.begin());
        }
        ++rows_;
    }

    // The rows in the order of their values, each once; the last piece cut to what it holds.
    void SortUnique()
    {
        std::vector<std::uint32_t> from(rows_);
        std::iota(from.begin(), from.end(), 0u);
        const auto less = [this](std::uint32_t a, std::uint32_t b) {
            const std::uint16_t *x = Row(a), *y = Row(b);
            return std::lexicographical_compare(x, x + columns_, y, y + columns_);
        };
        if (!std::is_sorted(from.begin(), from.end(), less)) {
            std::sort(from.begin(), from.end(), less);
        }
        // Row k is to be the old row from[k]: moved in place, one circle of rows after another.
        std::vector<std::uint16_t> kept(columns_);
        for (std::size_t k = 0; k < rows_; ++k) {
            if (from[k] == k) {
                continue;
            }
            std::copy_n(Row(k), columns_, kept.begin());
            std::size_t to = k;
            while (from[to] != k) {
                const std::size_t next = from[to];
                std::copy_n(Row(next), columns_, Row(to));
                from[to] = static_cast<std::uint32_t>(to);
                to = next;
            }
            std::copy_n(kept.begin(), columns_, Row(to));
            from[to] = static_cast<std::uint32_t>(to);
        }
        std::size_t out = 0;
        for (std::size_t k = 0; k < rows_; ++k) {
            if (out && std::equal(Row(k), Row(k) + columns_, Row(out - 1))) {
                continue;
            }
            if (out != k) {
                std::copy_n(Row(k), columns_, Row(out));
            }
            ++out;
        }
        rows_ = out;
        pieces_.resize((rows_ + kPieceRows - 1) / kPieceRows);
        const std::size_t last = rows_ % kPieceRows;
        if (last) {
            auto cut = std::make_unique<std::uint16_t[]>(last * columns_);
            std::copy_n(pieces_.back().get(), last * columns_, cut.get());
            pieces_.back() = std::move(cut);
        }
    }

    std::size_t Rows() const { return rows_; }
    bool Bad() const { return bad_; }

    std::int32_t At(std::size_t row, int column) const
    {
        const auto c = static_cast<std::size_t>(column);
        return values_[c][Row(row)[c]];
    }

private:
    std::uint16_t *Row(std::size_t row) const
    {
        return pieces_[row / kPieceRows].get() + row % kPieceRows * columns_;
    }

    std::size_t columns_ = 0, rows_ = 0;
    bool bad_ = false;
    std::vector<std::vector<std::int32_t>> values_;
    std::vector<std::unique_ptr<std::uint16_t[]>> pieces_;
};

} // namespace core::reimpl::offline
