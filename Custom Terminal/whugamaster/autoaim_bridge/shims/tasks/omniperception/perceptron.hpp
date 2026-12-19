#pragma once
// Tracker only needs DetectionResult from this otherwise broad header.
// Avoid transitively including unused camera / YOLO / CUDA declarations.
// The actual DetectionResult and Tracker implementations remain original.
#include "tasks/omniperception/detection.hpp"
