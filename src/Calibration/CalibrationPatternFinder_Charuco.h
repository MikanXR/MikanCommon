#pragma once

#include "CalibrationPatternFinder.h"

#include <vector>

// The fraction of a board's corners that a finder set to accept partial boards asks for
static constexpr float k_partialBoardMinCornerFraction= 1.f / 3.f;

// The points a ChArUco board's inner corners are solved against, numbered row by row as
// OpenCV numbers them: for a pose solve on the XZ plane in millimeters, for lens
// calibration on the XY plane in millimeters, and the pose solve's points again as the
// renderer wants them, in meters
void buildCharucoBoardGeometry(int charucoRows, int charucoCols, float charucoSquareLengthMM,
							   OpenCVCalibrationGeometry& outLensCalibrationGeometry,
							   OpenCVCalibrationGeometry& outSolvePnPGeometry,
							   OpenGLCalibrationGeometry& outOpenGLSolvePnPGeometry);

// Whether a set of found corners is enough to solve the board's pose from. A set short
// of the whole board also has to reach across at least half of the board's corner rows
// and half of its corner columns, so that corners bunched in one patch are refused.
bool isCharucoCornerSetUsable(const t_opencv_pointID_list& cornerIDs, int cornerRows, int cornerCols,
							  int minCornerCount);

class CalibrationPatternFinder_Charuco : public CalibrationPatternFinder
{
public:
	// Squares across, then squares down, as CalibrationPatternDesc holds them
	CalibrationPatternFinder_Charuco(int frameWidth, int frameHeight, int charucoCols, int charucoRows,
									 float charucoSquareLengthMM, float charucoMarkerLengthMM,
									 eCharucoDictionaryType charucoDictionaryType);
	virtual ~CalibrationPatternFinder_Charuco();

	// The number of inner corners the board has, and the number found in the last frame searched
	int getCornerCount() const;
	int getLastDetectedCornerCount() const;
	// The fewest corners a frame is accepted with. Every corner unless set lower.
	// Lens calibration wants every corner: a board seen in part is a frame with
	// marginal viewing conditions, and those fed solves with a wild focal length.
	// A pose solve against a known lens can take less.
	void setMinCornerCount(int minCornerCount);
	void acceptPartialBoards();

	virtual eCalibrationPatternType getCalibrationPatternType() const override
	{
		return eCalibrationPatternType::mode_charuco;
	}
	virtual bool findNewCalibrationPattern(const float minSeperationDist= 0.f) override;
	virtual bool getCurrentCalibrationPattern(t_opencv_point2d_list& outImagePoints,
											  cv::Point2f outBoundingQuad[4]) const override;
	virtual bool fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
												  t_opencv_pointID_list& outImagePointIDs,
												  cv::Point2f outBoundingQuad[4]) override;

	// Every marker the last search found on the board and the id of each, in
	// step. For an overlay that shows what the detector sees.
	const std::vector<t_opencv_point2d_list>& getDetectedMarkerCorners() const;
	const std::vector<int>& getDetectedMarkerIds() const;

protected:
	class CharucoBoardData* m_markerData;
	int m_minCornerCount= 0;
};
