#pragma once

/// \file
/// Compiler-specific directives.

#if defined(__clang__)
#	define LOTUS_PRAGMA_PUSH_DIAGNOSTICS                              _Pragma("clang diagnostic push")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_ANONYMOUS_ENUM_CONVERSION  _Pragma("clang diagnostic ignored \"-Wdeprecated-anon-enum-enum-conversion\"")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_DEPRECATED_DECLARATIONS    _Pragma("clang diagnostic ignored \"-Wdeprecated-declarations\"")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_IMPLICIT_INT_CONVERSION    _Pragma("clang diagnostic ignored \"-Wimplicit-int-conversion\"")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_MISSING_METHOD_RETURN_TYPE _Pragma("clang diagnostic ignored \"-Wmissing-method-return-type\"")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_SIGN_CONVERSION            _Pragma("clang diagnostic ignored \"-Wsign-conversion\"")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_UNUSED_PARAMETER           _Pragma("clang diagnostic ignored \"-Wunused-parameter\"")
#	define LOTUS_PRAGMA_POP_DIAGNOSTICS                               _Pragma("clang diagnostic pop")
#elif defined(_MSC_VER)
#	define LOTUS_PRAGMA_PUSH_DIAGNOSTICS                              _Pragma("warning(push)")
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_ANONYMOUS_ENUM_CONVERSION  // TODO
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_DEPRECATED_DECLARATIONS    // TODO
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_IMPLICIT_INT_CONVERSION    // TODO
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_MISSING_METHOD_RETURN_TYPE // TODO
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_SIGN_CONVERSION            // TODO
#	define LOTUS_PRAGMA_IGNORE_DIAGNOSTICS_UNUSED_PARAMETER           // TODO
#	define LOTUS_PRAGMA_POP_DIAGNOSTICS                               _Pragma("warning(pop)")
#endif
