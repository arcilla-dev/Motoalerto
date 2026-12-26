# Motoalerto System

**A Portable Engine Condition Monitoring System for Older Carbureted Motorcycles**

## Overview

Motoalerto is a portable engine condition monitoring system designed to assess the operating condition of older carbureted motorcycles through sensor-based measurements.

The system utilizes an ESP32 microcontroller running ESP-IDF firmware to acquire and process sensor measurements, identify potential abnormalities, and transmit diagnostic reports to a web-based dashboard.

The system focuses on identifying potential engine abnormalities through vibration, acoustic, and temperature measurements.

## Features

- Multi-sensor engine condition monitoring.
- Local sensor acquisition and signal processing.
- Vibration, acoustic, and temperature analysis.
- Threshold-based abnormality detection.
- Event-driven diagnostic report transmission.
- Web-based diagnostic report visualization.
- Historical abnormality tracking.
- Maintenance recommendations.

## System Architecture

The system consists of three primary components:

1. **Embedded Firmware** – Handles sensor acquisition, signal processing, and diagnostic classification.
2. **Backend and Database** – Receives, validates, and stores diagnostic reports.
3. **Web Dashboard** – Displays diagnostic results, historical records, and maintenance information.

## Repository Structure

motoalerto-system/
├── firmware/
├── dashboard/
├── hardware/
├── docs/
└── README.md

## Technology Stack

### Embedded System
- ESP32
- ESP-IDF
- C

### Web Dashboard
- Next.js
- TypeScript
- Vite
- Tailwind CSS

### Backend and Database
- Supabase
- PostgreSQL

## Installation and Setup

Refer to the individual component directories for their respective installation and configuration instructions.

### Firmware

See `firmware/README.md` for ESP-IDF setup, configuration, compilation, and flashing instructions.

### Dashboard

See `dashboard/README.md` for frontend dependencies, environment configuration, and development instructions.

## Diagnostic Data Management

Motoalerto follows an event-driven reporting approach.

- Normal measurements are processed locally and are not uploaded.
- Flagged measurements generate diagnostic reports.
- The latest flagged condition is retained for reference.
- Historical diagnostic reports follow a rolling 60-day retention policy.
- Maintenance records may be retained separately from diagnostic measurement data.

## Limitations

- Designed for stationary engine condition assessment.
- Diagnostic classifications depend on established measurement thresholds.
- The system does not provide definitive mechanical diagnoses.
- Maintenance recommendations are advisory and should not replace professional inspection.

## Contributors

[Add thesis team members and their respective contributions.]

## License

See the `LICENSE` file for licensing information.ard