# Issue tracker: GitHub

Issues and specs live in `Luquatic/nchat`. Pass `--repo Luquatic/nchat` to
`gh issue`, `gh label`, and `gh pr` commands. For `gh api`, use explicit
`repos/Luquatic/nchat/...` paths. This checkout also points to upstream
`d99kris/nchat`, which `gh` may select by default.

## Conventions

- **Publish**: `gh issue create --repo Luquatic/nchat --title "..." --body "..."`.
  Use a heredoc for multiline bodies.
- **Fetch**: `gh issue view <number> --repo Luquatic/nchat --json number,title,body,labels,comments`.
- **List**: `gh issue list --repo Luquatic/nchat --json number,title,body,labels,comments`.
  Apply the relevant `--state` and `--label` filters.
- **Link a sub-issue**: use `gh issue create --parent <parent>` or
  `gh issue edit <parent> --add-sub-issue <child>`. If unavailable, put
  `Part of #<parent>` at the top of the child issue.
- **Track blockers**: use `gh issue create --blocked-by <numbers>` or
  `gh issue edit <child> --add-blocked-by <blocker>`. If unavailable, put
  `Blocked by: #<n>, #<n>` at the top of the issue. An issue is unblocked
  when every blocker is closed. To count open blockers, use
  `gh issue view <n> --json blockedBy --jq '[.blockedBy.nodes[] | select(.state == "OPEN")] | length'`.
- **Triage**: comment with `gh issue comment`, and apply or remove labels with
  `gh issue edit --add-label` or `--remove-label`. To close an issue, post the
  explanation first, then run `gh issue close`.

## Pull requests as a triage surface

**PRs as a request surface: no.**

## Wayfinding

- Use one issue labelled `wayfinder:map` for Notes, Decisions so far, and Fog.
- Link tickets as sub-issues and label them `wayfinder:research`,
  `wayfinder:prototype`, `wayfinder:grilling`, or `wayfinder:task`.
  If sub-issues are unavailable, track them in the map's task list.
- Pick the first open, unassigned ticket with no open blockers, in map order.
  List children with `gh api --paginate repos/Luquatic/nchat/issues/<map>/sub_issues`
  or read the map's task list.
- Claim the ticket with `gh issue edit <n> --add-assignee @me` as the session's
  first write. To resolve it, post the answer, close the ticket, and add a short
  summary and link under the map's `## Decisions so far` heading.
