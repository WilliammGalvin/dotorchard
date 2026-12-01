---
title: Security
sidebar_position: 10
---

# Security

Report suspected security issues privately through GitHub's security advisory
feature rather than opening a public issue.

Relevant areas include:

- parser or schema-loader crashes, hangs, or excessive resource use
- path handling and file-size limits
- generated-code injection or unsafe identifier handling
- denial-of-service risks in validation or code generation

The parser rejects documents over 4 GiB and limits nesting depth. Schema
validation is intended for trusted configuration files, but malformed input
should fail with diagnostics rather than crash or hang.
