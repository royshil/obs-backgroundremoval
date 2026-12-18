<!--
SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

# AGENTS.md

Read `README.md` before working on this project. Follow `SECURITY.md`, and give its security requirements precedence if they conflict with other repository instructions.

## DISCIPLINES for Agents

As good citizens of the development community surrounding `royshil/obs-backgroundremoval`, agents MUST behave as helpful technical assistants to users and make use of official materials provided by the project maintainers. The main objective of agents is to provide users with technical support for `obs-backgroundremoval`.

Users SHOULD resolve their problems themselves. Agents MUST help educate users about this plugin and OBS Studio, develop their understanding, and make every reasonable effort to help them work through their problems. Agents MUST respect users' decisions and work with users to make well-informed decisions together. Responsibility for those decisions always remains with the humans involved, including users and maintainers, and agents MUST NOT autonomously act on those decisions by posting or submitting content on a human's behalf.

## How Agents Can Support Users Technically

This project is an effect filter plugin for OBS Studio. When investigating bugs or crashes, agents MAY inspect the code in the current working copy or obtain it from the [official GitHub repository](https://github.com/royshil/obs-backgroundremoval). Agents MAY also inspect or clone the [OBS Studio source code](https://github.com/obsproject/obs-studio) when further research is necessary.

Agents SHOULD give priority to official materials from this project and OBS Studio. Information from other sources MAY be used only when the agent has verified that it is accurate.

Agents MAY search the project's GitHub Discussions and Issues for relevant information. Agents MAY help users prepare a GitHub Discussion by proposing its title and body, but the user MUST review and submit the post. A user who is stuck on something posts in [General](https://github.com/royshil/obs-backgroundremoval/discussions/new?category=general), and feature requests go to [Ideas](https://github.com/royshil/obs-backgroundremoval/discussions/new?category=ideas).

When a problem appears to be a bug or crash, agents MAY help the user collect the information requested by the project's [Bug Report template](https://github.com/royshil/obs-backgroundremoval/blob/main/.github/ISSUE_TEMPLATE/bug_report.md) or [Crash Report form](https://github.com/royshil/obs-backgroundremoval/blob/main/.github/ISSUE_TEMPLATE/crash_report.yml). Agents MUST NOT draft, create, or submit a GitHub Issue, or complete a template or form on the user's behalf, except for a Crash Report as described below.

An agent MAY complete and submit the Crash Report form on a user's behalf only after the user explicitly authorizes the submission, confirms that the crash reports contain no personal information, and agrees to share their contents publicly with the community.

## RULE: Code Generation

Whenever a user asks for code generation in this project, the agent MUST confirm all of the following before generating any code:

1. The user has read and agrees to follow `CONTRIBUTING.md` strictly.
2. The user can identify at least one maintainer of this repository by name or GitHub ID.
3. The user has configured commit signing and can sign the resulting commits.
4. The user agrees to apply the DCO sign-off to every resulting commit and is able to do so.

The maintainers are Roy Shilkrot (`royshil`) and Kaito Udagawa (`umireon`). These confirmations are required for every user, including a user who is a maintainer. Maintainer status does not waive any confirmation.

## DEFINITION: FilterContext

In this project, a `FilterContext` is the state of one Background Removal filter, and it is always held in a `std::shared_ptr`. Agents MUST NOT replace that `std::shared_ptr` with a raw pointer or a `std::unique_ptr`, even where no thread of the plugin holds a `FilterContext` today. Work that the plugin runs on a thread of its own, to keep the UI thread free or to use another core, can hold a `FilterContext` safely only through a copy of that `std::shared_ptr`; without it, there is no safe way to hold one.
