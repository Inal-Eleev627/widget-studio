# benchmark-reports Specification

## Purpose
Record performance measurements by version and commit so developers can compare builds offline without rerunning the benchmarks.

## Requirements

### Requirement: Store one report for each measured build
Benchmarks SHALL store all requested workloads in a JSON file keyed by the product version and full Git commit in a common directory.

#### Scenario: Repeat a successful run
- **WHEN** another run for the same version and commit succeeds
- **THEN** its full report replaces the previous file without changing other builds

#### Scenario: Preserve the previous result on failure
- **WHEN** a requested workload fails or the report is invalid
- **THEN** the previous valid report remains available

### Requirement: Inspect reports offline
The project SHALL provide offline HTML charts for the saved measurements.

#### Scenario: Compare two builds
- **WHEN** the user chooses two builds and a statistic
- **THEN** the charts identify each build and compare corresponding values in the same units

#### Scenario: Missing workload
- **WHEN** a build lacks a measurement
- **THEN** the viewer distinguishes missing values from measured zeroes
