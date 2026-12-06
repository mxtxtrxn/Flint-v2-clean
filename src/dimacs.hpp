#pragma once

#include <istream>
#include <ostream>
#include <string>

#include "formula.hpp"

namespace flint {

/// Parses a DIMACS CNF stream. Rejects malformed headers, out of range
/// literals, unterminated clauses and a clause count that disagrees with the
/// header.
ParseResult parse_dimacs(std::istream& input);

/// Opens and parses a DIMACS CNF file.
ParseResult load_dimacs(const std::string& path);

/// Writes the formula in DIMACS CNF form.
void write_dimacs(std::ostream& output, const Formula& formula);

}  // namespace flint
