# Code signing policy

> **Status:** LlamaC releases are not signed yet. This policy applies from the first signed release.

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

Windows shows **SignPath Foundation** as the publisher of signed files, because the certificate belongs to the foundation.

## What is signed

`llamac.exe` and `kanban.exe`, both built from the source code in [this repository](https://github.com/merlinwarage/LlamaC). Programs from other projects are not signed under this policy. That includes Llama-Runner, which LlamaC can download for you.

## How a release is made

1. GitHub Actions builds both programs from the public source code and runs all tests ([build workflow](https://github.com/merlinwarage/LlamaC/blob/main/.github/workflows/build.yml)).
2. The approver checks the build and approves its signing by hand. No release is signed automatically.
3. The signed programs are scanned with Microsoft Defender and published on the [Releases page](https://github.com/merlinwarage/LlamaC/releases).

## Team

| Role | Members |
| --- | --- |
| Committers and reviewers | [merlinwarage](https://github.com/merlinwarage) |
| Approvers | [merlinwarage](https://github.com/merlinwarage) |

Changes from anyone else are reviewed by a committer before they are accepted. All team members use two-factor authentication for GitHub and SignPath.

## Privacy

See the [privacy policy](https://github.com/merlinwarage/LlamaC/blob/main/PRIVACY.md).

## Reporting a problem

If a signed file looks wrong, or an antivirus program reports it, open an [issue](https://github.com/merlinwarage/LlamaC/issues) with the version and the file's SHA-256.
