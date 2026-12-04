#pragma once

#include "CalibrationPatternFinder.h"

#include <vector>

class CalibrationPatternFinder_Aruco : public CalibrationPatternFinder
{
public:
	CalibrationPatternFinder_Aruco(int frameWidth, int frameHeight, float markerLengthMM, int desiredArucoId,
								   eCharucoDictionaryType arucoDictionaryType);
	virtual ~CalibrationPatternFinder_Aruco();

	virtual eCalibrationPatternType getCalibrationPatternType() const override
	{
		return eCalibrationPatternType::mode_aruco;
	}
	virtual bool findNewCalibrationPattern(const float minSeperationDist= 0.f) override;
	// The square-marker solve rather than the general one the other patterns use
	virtual bool estimateNewCalibrationPatternPose(glm::dmat4& outCameraToPatternXform) override;
	virtual bool getCurrentCalibrationPattern(t_opencv_point2d_list& outImagePoints,
											  cv::Point2f outBoundingQuad[4]) const override;
	virtual bool fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
												  t_opencv_pointID_list& outImagePointIDs,
												  cv::Point2f outBoundingQuad[4]) override;

	// Every marker the last search found, the wanted one or not, and the id of
	// each, in step. For an overlay that shows what the detector sees.
	const std::vector<t_opencv_point2d_list>& getDetectedMarkerCorners() const;
	const std::vector<int>& getDetectedMarkerIds() const;

	// Finds the marker in a grayscale image that needs no undistortion, a recorded
	// marker shot, and solves its aperture-relative pose with the detector, corner
	// geometry, and solve the finder uses on a live view, so both land on the same
	// pose for the same pixels
	static bool estimateMarkerPoseInImage(const cv::Mat& grayscaleImage, const MikanMonoIntrinsics& intrinsics,
										  float markerLengthMM, int desiredArucoId,
										  eCharucoDictionaryType dictionaryType, glm::dmat4& outApertureToMarkerXform);

protected:
	class ArucoBoardData* m_markerData;
};
