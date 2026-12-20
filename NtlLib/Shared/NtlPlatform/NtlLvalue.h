// NtlAsLvalue(expression): hand a temporary to a parameter declared `T&`.
//
// MSVC accepts `Function(MakeValue())` for `void Function(Value&)`; the standard (clang, gcc) does not. The
// client has hundreds of such calls. Wrapping the argument gives exactly what MSVC does: the temporary lives
// until the end of the full expression and the callee gets a modifiable reference to it.
#pragma once

template <typename Value>
inline Value& NtlAsLvalue(Value&& value)
{
	return value;
}
