# Twisted Builds Codex handoffs

Follow the repository guidance in [CLAUDE.md](CLAUDE.md) and the current task in the [master requirements](Twisted_Builds_Master_Requirements_2026-12-06.md).

## Completion message

Master requirement 088 applies to the visible final Codex reply. When the assigned developer work, applicable verification, deliverables, and completion report are finished, put `DONE` on a line by itself at the end of that reply. List any pending customer checks separately. If the assigned developer work is blocked, report the blocker and the remaining action, and reserve the completion marker for a finished task.

## Cross-platform support and upstream contributions

- Support Windows, Linux, and macOS for every user-facing feature. Preserve the accepted behavior on all three systems, including existing project files. When an existing implementation depends on one OS, correct the dependency and add a regression check for the affected behavior.
- Build and run the applicable tests on all three operating systems before calling a change upstream-ready. For changes involving native menus, dialogs, file handling, or packaging, verify the affected platform-specific path. Record the systems, architectures, and checks actually exercised, with any gaps.
- Prepare upstream pull requests in small, independently reviewable batches. Give each PR one coherent purpose with its related tests and necessary documentation. State dependencies, expected behavior, and how the maintainer can verify it. Keep unrelated catalog, UI, packaging, and cleanup work in separate PRs.
