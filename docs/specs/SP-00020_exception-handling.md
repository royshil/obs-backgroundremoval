---
# SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
#
# SPDX-License-Identifier: Apache-2.0
kind: Design principle
platforms: All
---

# SP-00020: Exception handling

## Principle

No exception leaves the plugin's C++ code. Every function that something outside that code calls
catches every exception. On `std::bad_alloc` it does nothing but return its failure value at once,
and it logs any other exception before it gives up what it was doing. The plugin never crashes OBS
because of an exception.

## Rationale

libobs, the OBS frontend and Qt call the plugin through C functions and callbacks. An exception
that reaches them cannot be handled there, and a C++ exception that leaves a `noexcept` function or
a thread body calls `std::terminate`, which takes OBS and the user's stream or recording down with
it. A filter that fails should stop doing its own work and leave the rest of OBS running.

`std::bad_alloc` is the exception to logging. The C++ standard makes `std::bad_alloc` the way an
allocation reports that it failed, so the plugin takes it as exactly that, the failure of the
operation that allocated, and adds nothing of its own: it neither logs it nor crashes OBS, as
`obs_crash` would. Whether memory runs out for OBS as a whole is for OBS to handle; libobs itself
crashes when one of its own allocations fails (`bmalloc` in `libobs/util/bmem.c`).

Assigning to a `bool` is allowed all the same, because it allocates nothing. It is a built-in
assignment to a scalar, not a function call, and the C++ standard places no allocation in a
handler: the only allocation that exception handling makes is that of the exception object, which
is done in an unspecified way and not by a global allocation function ([except.throw]/4,
[basic.stc.dynamic.allocation]/5). Handling no exception gives no thread synchronization either
([except.throw]/4), so the flag is one that only its own thread reads and writes.

## Requirements

1. A function with C linkage, an OBS or Qt callback and the body of a thread that the plugin starts
   are `noexcept`. Each one catches every exception that its body can throw, with `catch (...)`
   last.
2. Every `try` block that catches `std::exception` catches `std::bad_alloc` before it, and that
   handler MUST NOT do anything else: it does not log and does not call `obs_crash`. In a function
   that has a failure value, such as `false` or `nullptr`, the handler returns it at once. In a
   function that returns nothing, the handler is empty, or holds only `return;` where the handler
   of `std::exception` for the same `try` block returns too. The one thing it may do before that
   is to assign `true` to a `bool` member that marks the object as failed for good, such as
   `isCrashed_` of `FilterContext`, without reading it. Only a member function of that object
   assigns it, to its own member; a static callback never sets it through a pointer to the
   object, such as the `std::shared_ptr` that libobs holds. It is never assigned in the
   function-try-block of a constructor or a destructor, where referring to a member is undefined
   behavior ([except.handle]/11).
3. Any other `std::exception` is logged, together with `what()` and what the function was doing,
   and an exception of any other type is logged as an unknown error. An exception whose message is
   fixed and whose detail is a field is logged with that detail as well (SP-00021). The function
   then returns as it does on any other failure.
4. Within the plugin's C++ code, between functions that only the plugin calls, exceptions may
   propagate. Only the functions of Requirement 1 have to stop them.

## Rejected alternatives

- Calling `obs_crash` on `std::bad_alloc`: it takes OBS down for what the standard reports as the
  failure of one operation, and whether memory runs out for OBS as a whole is for OBS to handle.
- Logging `std::bad_alloc` like any other exception: the plugin takes it as the failure of the
  operation that allocated, and adds nothing of its own (Rationale).

## Verified by

- In `src/`, every `catch (const std::exception &)` comes after a
  `catch (const std::bad_alloc &)` whose handler holds nothing but a `return`, with the failure
  value when the function has one, preceded at most by the assignment of `true` to a `bool`
  member of Requirement 2.
- Every function of Requirement 1 is `noexcept` and ends its handlers with `catch (...)`.
