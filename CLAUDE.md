This repository is the Linux implementation of a DJI RC joystick driver.
It was cloned from Github, but is not currently connected to a repository, but treat it as if it is (ex. update the readme, following the original writing style). All code should be written in a human style, with all lowercase non-formatted comments being placed and spaced out.

The current project communicates with a DJI RC and translates its controller input into a virtual joystick recognized by Linux. The repository's existing implementation is the primary reference for understanding DJI RC communication, packet formats, protocol behavior, controller-state decoding, input mappings, and device behavior.

This repository is currently being used as the starting point for a macOS port. The intended target is modern macOS, with Apple Silicon support being particularly important.

The eventual macOS application should communicate with the DJI RC over its existing supported connection method and expose the controller's inputs as a normal macOS game controller/joystick. The intended consumer is ordinary macOS software such as Liftoff.

The existing Linux implementation and its protocol behavior should be treated as authoritative unless investigation demonstrates that a particular behavior is Linux-specific or incorrect.

The project should remain maintainable as a cross-platform codebase. Linux functionality should be preserved where practical, and platform-specific functionality should be isolated rather than unnecessarily duplicated.

The macOS implementation should use appropriate modern macOS mechanisms rather than assuming Linux device interfaces exist on macOS. In particular, the Linux virtual-input mechanism is expected to require a platform-specific replacement.

The primary technical goal is controller input. This project is not intended to provide autonomous flight functionality or modify the DJI RC's flight-control behavior.

Development should favor a native Apple Silicon implementation while avoiding unnecessary restrictions that would prevent Intel macOS support if compatibility can be retained without significant additional complexity.

The repository may contain assumptions, dependencies, or implementation details that are not immediately apparent from this file. The source code, build configuration, and existing documentation should therefore be considered the definitive technical references for the current implementation.

This file provides persistent project context only. Task-specific implementation instructions, investigation procedures, architectural decisions, and acceptance criteria should be provided separately when assigning work.
