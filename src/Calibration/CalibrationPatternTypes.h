#pragma once

// The kinds of calibration pattern and what describes one. No OpenCV here, so
// a settings header can name these without taking on the finders.

enum class eCalibrationPatternType : int
{
	INVALID= -1,

	mode_chessboard,
	mode_charuco,
	mode_aruco,

	COUNT
};

enum class eCharucoDictionaryType : int
{
	INVALID= -1,

	DICT_4X4,
	DICT_5X5,
	DICT_6X6,
	DICT_7X7,

	COUNT
};

// What a lens calibration pattern is, enough to build its finder
struct CalibrationPatternDesc
{
	eCalibrationPatternType type= eCalibrationPatternType::mode_charuco;
	// Squares across and down, so the inner corner grid is one less each way
	int cols= 11;
	int rows= 8;
	float squareLengthMM= 16.f;
	// Charuco only
	float markerLengthMM= 12.f;
	eCharucoDictionaryType dictionary= eCharucoDictionaryType::DICT_6X6;
};
