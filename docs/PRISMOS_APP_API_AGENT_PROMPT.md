# PrismOS Application API Coding-Agent Prompt

Copy the prompt below into a coding agent working in the PrismOS repository.
It asks the agent to create a public, usable application API and integrate it
as a first-class project type in PrismIDE.

---

You are a senior systems and application-platform engineer working in the
existing PrismOS repository. Implement a documented, safe application API
that lets PrismOS developers build useful applications, and integrate its
project type into the native PrismIDE desktop app. Deliver working code,
tests, examples, build/installation integration, and documentation. Do not
stop at a design proposal or a mock UI.

The goal is a small but coherent application ecosystem: a developer can
create a project in PrismIDE, use supported OS APIs from source, build and
run it, understand its limits, and distribute the resulting PrismOS package.
Preserve existing apps, project formats, package compatibility, and user data.
Implement a reliable MVP first, then extend it only where the current runtime
and resource limits permit.

## 1. Start by inspecting the real platform

Read the current PrismIDE implementation and guide, PrismCC compiler and
bytecode VM, app/package formats and loader, console app runtime, GUI app
ABI/SDK, GUI protocol and desktop service handlers, driver API, filesystem
and VFS, boot/desktop installer, Makefile, and related tests. Trace each
existing API from the application-facing call through validation to its
implementation. Identify what runs in user mode, what runs in the kernel or
desktop, and which execution paths are isolated from one another.

In particular, keep these distinctions explicit:

- The existing PrismCC `APP` target produces a BCVM bytecode package. It is
  not automatically a native GUI package and it does not inherit the
  user-mode GUI SDK.
- PrismOS GUI desktop applications use a separate user-mode ABI and currently
  built-in applications use the GUI SDK/protocol and OS build toolchain.
- `PDR` driver packages have a different lifecycle, privilege boundary, and
  service model. They are not ordinary applications.
- The IDE's Run preview may intentionally be more restricted than a fully
  launched package.

Do not claim these targets or runtimes are interchangeable. Choose the
smallest architecture that genuinely supports the requested API and can be
built, installed, and run in this repository. If a desired capability cannot
be safely exposed to PrismCC bytecode with the current architecture, say so,
implement a useful supported subset, and document the limitation rather than
faking it.

Search for existing helpers and conventions before adding interfaces. Prefer
one versioned public API and shared implementation over duplicate built-ins,
IDE-only behavior, or a parallel runtime. Do not make unrelated changes.

## 2. Define the public application API

Create a small, stable API for ordinary PrismOS applications. It must have a
clear application-facing contract: names, parameters, return values, error
behavior, supported contexts, limits, and API versioning. The API should be
discoverable from project templates and documentation, not require developers
to read kernel internals.

### Required MVP capabilities

Expose and test a useful minimum set of safe services, choosing the mechanism
appropriate to the real runtime:

- **Application identity and lifecycle:** a documented entry point and
  predictable normal exit/error behavior. Document how arguments or
  application metadata are handled if supported. Do not invent lifecycle
  callbacks that the runtime cannot invoke.
- **Text and input:** bounded text output, readable status/errors, and
  keyboard/text input with documented blocking or nonblocking behavior.
- **Yielding and time:** a safe way to yield to the OS, plus a bounded clock
  or elapsed-time facility if the platform supports it.
- **User data:** constrained file operations rooted in an application/user
  data area, if they can be safely implemented. Validate paths and lengths at
  the OS/runtime boundary; do not expose raw disk access or arbitrary kernel
  paths. If persistent data access is not feasible for the selected runtime,
  provide a real, explicit error and document the restriction.
- **Failure reporting:** every API operation must have deterministic,
  documented success/failure results. Do not return success-shaped defaults
  after an invalid request or silently ignore a failure.

Consider adding a basic event/window/widget API only if it can be delivered
through the existing, supported GUI runtime safely. If GUI applications
cannot be created from the selected project language and package format,
do not label console bytecode as a GUI application. Either implement a
clearly separate supported GUI-app project/package path that the OS can load,
or ship the honest application API MVP for the existing runtime and document
GUI authoring as a distinct future capability. Do not create two incompatible
public API surfaces without a deliberate, documented reason.

### API design requirements

- Keep the API small, versioned, and additive where possible.
- Use explicit types and bounds that PrismCC and the target runtime can
  represent. Specify string encoding, maximum lengths, ownership, and whether
  results are copied or retained.
- Make blocking behavior, input cancellation, EOF, and errors unambiguous.
- Provide consistent error reporting. Prefer documented result codes or
  status/value pairs over ambiguous magic values.
- Define behavior for unavailable services and API-version mismatches.
- Reuse existing services when their semantics fit; do not expose an internal
  syscall number as the public API.
- If an API uses compiler built-ins, provide a discoverable reference/header
  convention and implement the built-ins in the compiler/runtime, not only
  in an IDE template.
- If it uses runtime service calls, validate every operation, caller buffer,
  pointer, length, enum, path, and output at the trusted boundary.
- Do not expose physical memory, arbitrary syscalls, unrestricted filesystem
  access, raw device access, shell execution, or driver-only privileges to
  ordinary apps.

For any proposed API function, answer these implementation questions in code
and docs: what app targets can call it, how arguments are validated, what the
caller observes on failure, whether it can block, what resources it consumes,
and what happens when the service is unavailable.

## 3. Add a first-class PrismIDE project type

Add a distinct **Application** project type to PrismIDE's New Project flow.
Do not overload or silently reinterpret the existing APP/PDR target selector.
Use terminology that makes the output/runtime clear (for example, distinguish
**PrismOS Application** from **PrismCC APP bytecode** wherever both appear).

The project type must create a usable, valid starter project using only
supported syntax and API calls. The starter should demonstrate the core API
without requiring a network connection, external package, or undocumented
setup. Add an API-version declaration to the project metadata only if the
build/runtime can enforce or meaningfully report it.

Provide at least:

- A project manifest with version, project name, startup source, and the
  selected application project/runtime kind. Keep it bounded, deterministic,
  readable, and compatible with PrismOS FAT32 filename constraints.
- A source file and, if useful for the chosen API, a small documented API
  header/module or library source.
- New, open, reopen-last, save, build, and run behavior consistent with the
  existing PrismIDE interaction model.
- Clear status and diagnostics for malformed manifests, unsupported API
  versions, missing files, compilation failures, packaging failures, and
  launch/runtime failures.
- A documented output package name and location. Never replace an existing
  user file silently; use an explicit overwrite confirmation consistent with
  existing IDE behavior.
- A migration/compatibility policy: existing projects and disks must keep
  working, and adding this project type must not convert or overwrite them.

If the current manifest format is insufficient, extend it compatibly or add
a separately versioned manifest for this distinct type. Validate paths and
keep all project-owned inputs/outputs inside the project root. Reject
traversal, malformed paths, unsupported extensions, invalid names, and
oversized manifests/sources rather than truncating or guessing.

### Build and run must be real

- Use the in-OS PrismCC compiler and the real package/runtime path for the
  selected project type. Do not call a host compiler from PrismOS or simulate
  compiler/runtime output.
- If output is a BCVM package, ensure the VM actually implements every public
  API operation used by the template and examples. Package loading and
  execution must work outside the IDE as well.
- If output is a native GUI package, ensure the repository's normal build,
  app loader, desktop installer, and runtime can build and load it. Do not
  present a source-level facade as native GUI support unless it produces a
  valid loadable GUI package.
- Run must execute the newly built project, not stale output. Clearly explain
  whether it writes a distributable package or uses an in-memory preview.
- The IDE's preview must not accidentally grant more permissions than normal
  app execution. If the preview cannot implement a public API, report that
  limitation explicitly instead of pretending the app ran successfully.
- Existing Run behavior for ordinary PrismCC APP projects must remain
  intact. Do not allow application code to bypass the VM's instruction,
  memory, output, or syscall restrictions.
- Stop and close operations must safely release runtime state and must not
  leave a running instance or API resource behind.

## 4. Developer experience and ecosystem artifacts

An application API is useful only if a developer can learn and exercise it.
Provide:

- A concise API reference with signatures, semantics, examples, errors,
  blocking behavior, resource limits, version compatibility, and explicit
  unsupported capabilities.
- A walkthrough for creating, editing, building, running, stopping,
  packaging, and launching an application from PrismIDE and the PrismOS
  desktop/console as appropriate.
- A minimal starter project that builds and runs as generated.
- At least one representative example that demonstrates more than printing
  a fixed greeting (for example, reading user input, validating it, and
  reporting a result; or a small persistent-data workflow if that API exists).
- An explanation of how API revisions and older application packages are
  handled. Do not promise forward/backward compatibility unless it is tested.
- Correct terminology and links in the PrismIDE guide, PrismCC reference,
  README, and any relevant built-in app/developer docs.

Keep the initial API deliberately small. Do not add a package registry,
network client, GUI designer, language server, general shell, or unrelated
tooling unless the existing repository already has a safe, directly reusable
facility and it is essential to the working API.

## 5. Runtime safety and resource limits

PrismOS is a small OS with isolated user applications and bounded kernel
resources. Preserve that model.

- Treat all application-provided strings, pointers, lengths, paths, IDs,
  operation codes, and output buffers as untrusted.
- Validate at the trusted service/runtime boundary, not just in IDE code,
  sample wrappers, or compiler parsing.
- Bound allocations, stack use, source and manifest sizes, file counts,
  output, input, API call work, and execution time/instructions.
- Avoid unbounded scans, blocking the desktop loop, busy waits, and
  synchronous work that freezes unrelated windows.
- Ensure cancellation, process exit, VM faults, invalid calls, and partial
  failures release resources and report truthful results.
- Keep ordinary applications separate from resident drivers and privileged
  system services. No privilege escalation through project metadata,
  filename, API version, or package contents.
- Maintain compatibility with old packages and system services, or make
  explicit version checks fail safely with actionable diagnostics.
- Preserve user data and installed apps during upgrades. Never overwrite an
  existing valid desktop app or project as an installation side effect.

The implementation must not introduce autonomous network access, arbitrary
command execution, or hidden background execution for user applications.
Applications should run only through explicit user/OS launch actions and
existing process lifecycle controls.

## 6. Testing requirements

Add focused tests for the actual new behavior, not just constants or helper
accessors. Cover as applicable:

- API argument validation, invalid operation/version handling, boundaries,
  unavailable services, and explicit error results.
- Output, input, yield, time, and user-data behavior, including truncation,
  malformed requests, and cancellation where supported.
- Compiler acceptance/rejection and clear diagnostics for API usage and
  unsupported targets.
- Project manifest parsing/serialization, path containment, FAT32 names,
  malformed/oversized inputs, and compatibility with existing project types.
- Building the starter project, package creation, overwrite refusal/approval,
  and launch using the real runtime.
- Run preview versus package execution, including a proof that Run executes
  current source and does not misreport preview-only support.
- Regression of existing PrismIDE APP/PDR builds, APP Run behavior, app
  loading, GUI apps, and filesystem services affected by the change.

Use the repository's existing test patterns and build targets. Do not add
tooling or dependencies unless the implementation requires them.

## 7. Integration and completion criteria

Integrate the project type and API into all necessary paths:

- PrismIDE UI, keyboard/menu commands, state, validation, diagnostics,
  build/run flow, and new/open/recent project flow.
- Compiler, runtime, API headers/libraries, app/package loader, and safe OS
  services required by the chosen design.
- Makefile and normal OS/ISO/package build rules.
- Desktop installation/launch flow and any required icon/metadata.
- User-facing and developer documentation, starter/example projects, and
  focused tests.

Keep changes surgical, follow existing naming/formatting/localization
patterns, update directly related docs, and do not leave placeholder methods,
dead UI, fake API calls, or TODO-only behavior for required capabilities.

Complete the work end-to-end. Before finishing:

1. Build the new starter project with the in-OS compiler and verify the
   generated package executes using the intended non-IDE runtime path.
2. Verify the project can be created, reopened, edited, built, and run in
   PrismIDE, with useful failure handling and no stale-source confusion.
3. Run focused API/compiler/project tests and all directly affected existing
   tests. Build the normal PrismOS bootable image and relevant packages.
4. If QEMU GUI testing is available, exercise the new project type from
   creation through successful run, an invalid API use/build failure, stop,
   and restart/reopen. Use a disposable disk; do not risk user data.
5. Run `git diff --check` and inspect only relevant failures or changes.

Finish with a concise but specific handoff: public API surface and version,
supported project/runtime kind, IDE workflow, package/launch location,
important security/behavior limits, files/areas changed, exact checks run,
and anything not runtime-tested. State any excluded capability clearly;
never imply a native GUI API or persistent-data API exists unless it was
actually implemented and verified.

---
