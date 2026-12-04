#pragma once

/// \file dot.hpp
/// \brief Umbrella header for the common `orchard::dot` API.
///
/// Includes the data model (`model/value.hpp`), low-level parsing
/// (`load.hpp`), the verified pipeline (`pipeline.hpp`), schema
/// validation (`schema/validator.hpp` is pulled in by the pipeline),
/// diagnostics, source files/spans, the writer, and the version.
///
/// Not included here (include explicitly when needed):
/// - `orchard/dot/syntax/lexer.hpp` — tokenizing,
/// - `orchard/dot/syntax/parser.hpp` — token-level parsing,
/// - `orchard/dot/schema/schema.hpp` — schema model and schema loading.
///
/// Quick start:
/// \code
/// #include <orchard/dot.hpp>
/// using namespace orchard::dot;
/// source_map map;
/// auto doc = load(map, "cherry.orchard");
/// if (!doc) { std::cerr << render_all(doc.error(), map); }
/// \endcode

#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/base/span.hpp>
#include <orchard/dot/load.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/pipeline.hpp>
#include <orchard/dot/syntax/writer.hpp>
#include <orchard/dot/version.hpp>
