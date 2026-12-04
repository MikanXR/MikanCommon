#include "CalibrationPatternFinder_Aruco.h"
#include "CameraMath.h"
#include "MathOpenCV.h"
#include "MathUtility.h"
#include "MathTypeConversion.h"

#include "opencv2/opencv.hpp"
#include "opencv2/calib3d/calib3d.hpp"
#include "opencv2/objdetect/aruco_detector.hpp"

//-- ArucoBoardData -----
class ArucoBoardData
{
public:
	ArucoBoardData()= default;

	int desiredArucoId= -1;
	float markerLengthMM= 0.f;

	cv::Ptr<cv::aruco::ArucoDetector> detector;
	std::vector<t_opencv_point2d_list> markerCorners;
	std::vector<int> markerVisibleIds;
};

//-- CalibrationPatternFinder_Aruco -----
static void initArucoBoardData(ArucoBoardData* markerData, OpenCVCalibrationGeometry& opencvSolvePnPGeometry,
							   OpenCVCalibrationGeometry& opencvLensCalibrationGeometry,
							   OpenGLCalibrationGeometry& openglSolvePnPGeometry, float markerLengthMM,
							   int desiredArucoId, eCharucoDictionaryType arucoDictionaryType)
{
	ArucoDictionaryPtr dictionary= CalibrationPatternFinder::getArucoDictionary(arucoDictionaryType);

	// Use corner refinement to get the best possible corner locations
	cv::aruco::DetectorParameters detectorParams;
	detectorParams.cornerRefinementMethod= cv::aruco::CORNER_REFINE_SUBPIX;

	markerData->desiredArucoId= desiredArucoId;
	markerData->markerLengthMM= markerLengthMM;
	markerData->detector= cv::makePtr<cv::aruco::ArucoDetector>(*dictionary.get(), detectorParams);

	// The Aruco board is a square, so we can hardcode the points in ARUCO_CCW_CENTER style
	// Solve PnP points are on the XZ Plane
	opencvSolvePnPGeometry.points.clear();
	opencvSolvePnPGeometry.points.push_back(cv::Point3f(-markerLengthMM / 2.f, 0.f, markerLengthMM / 2.f));
	opencvSolvePnPGeometry.points.push_back(cv::Point3f(markerLengthMM / 2.f, 0.f, markerLengthMM / 2.f));
	opencvSolvePnPGeometry.points.push_back(cv::Point3f(markerLengthMM / 2.f, 0.f, -markerLengthMM / 2.f));
	opencvSolvePnPGeometry.points.push_back(cv::Point3f(-markerLengthMM / 2.f, 0.f, -markerLengthMM / 2.f));

	// Derive the other geometry from the OpenCV SolvePnP geometry
	opencvLensCalibrationGeometry.points.clear();
	openglSolvePnPGeometry.points.clear();
	for (int index= 0; index < 4; index++)
	{
		// Solve PnP points are on the XZ Plane
		const cv::Point3f& openCVSolvePnPPoint= opencvSolvePnPGeometry.points[index];

		// Lens calibration points are on the XY Plane
		cv::Point3f openCVLensCalibrationPoint(openCVSolvePnPPoint.x, openCVSolvePnPPoint.z, 0.f);
		opencvLensCalibrationGeometry.points.push_back(openCVLensCalibrationPoint);

		// OpenCV -> OpenGL coordinate system transform
		// Rendering world units in meters, not mm
		glm::vec3 openGLPoint(openCVSolvePnPPoint.x * k_millimeters_to_meters,
							  -openCVSolvePnPPoint.y * k_millimeters_to_meters,
							  -openCVSolvePnPPoint.z * k_millimeters_to_meters);
		openglSolvePnPGeometry.points.push_back(openGLPoint);
	}
}

// Fills outImagePoints with the desired marker's corners, or empties it when the
// marker is not among those found. Returns whether any marker was found.
static bool detectDesiredMarker(ArucoBoardData* markerData, const cv::Mat& grayscaleImage,
								t_opencv_point2d_list& outImagePoints)
{
	outImagePoints.clear();
	markerData->markerCorners.clear();
	markerData->detector->detectMarkers(grayscaleImage, markerData->markerCorners, markerData->markerVisibleIds);

	for (size_t index= 0; index < markerData->markerVisibleIds.size(); ++index)
	{
		if (markerData->markerVisibleIds[index] == markerData->desiredArucoId)
		{
			outImagePoints= markerData->markerCorners[index];
			break;
		}
	}

	return markerData->markerVisibleIds.size() > 0;
}

CalibrationPatternFinder_Aruco::CalibrationPatternFinder_Aruco(int frameWidth, int frameHeight, float markerLengthMM,
															   int desiredArucoId,
															   eCharucoDictionaryType arucoDictionaryType)
	: CalibrationPatternFinder(frameWidth, frameHeight)
	, m_markerData(new ArucoBoardData())
{
	initArucoBoardData(m_markerData, m_opencvSolvePnPGeometry, m_opencvLensCalibrationGeometry,
					   m_openglSolvePnPGeometry, markerLengthMM, desiredArucoId, arucoDictionaryType);
}

CalibrationPatternFinder_Aruco::~CalibrationPatternFinder_Aruco() { delete m_markerData; }

bool CalibrationPatternFinder_Aruco::findNewCalibrationPattern(const float minSeperationDist)
{
	// Clear out the previous images points
	m_currentImagePoints.clear();

	// Fetch the source image buffer we are searching for the pattern in
	const cv::Mat* gsSourceBuffer= getGrayscaleVideoFrameInput();
	if (gsSourceBuffer == nullptr)
		return false;

	return detectDesiredMarker(m_markerData, *gsSourceBuffer, m_currentImagePoints);
}

bool CalibrationPatternFinder_Aruco::estimateMarkerPoseInImage(const cv::Mat& grayscaleImage,
															   const MikanMonoIntrinsics& intrinsics,
															   float markerLengthMM, int desiredArucoId,
															   eCharucoDictionaryType dictionaryType,
															   glm::dmat4& outApertureToMarkerXform)
{
	if (grayscaleImage.empty())
		return false;

	ArucoBoardData markerData;
	OpenCVCalibrationGeometry opencvSolvePnPGeometry;
	OpenCVCalibrationGeometry opencvLensCalibrationGeometry;
	OpenGLCalibrationGeometry openglSolvePnPGeometry;
	initArucoBoardData(&markerData, opencvSolvePnPGeometry, opencvLensCalibrationGeometry, openglSolvePnPGeometry,
					   markerLengthMM, desiredArucoId, dictionaryType);

	t_opencv_point2d_list imagePoints;
	detectDesiredMarker(&markerData, grayscaleImage, imagePoints);
	if (imagePoints.empty())
		return false;

	cv::Quatd cameraToMarkerRot;
	cv::Vec3d cameraToMarkerVecMM;
	if (!computeOpenCVCameraRelativeSquareMarkerTransform(intrinsics, imagePoints, markerData.markerLengthMM,
														  cameraToMarkerRot, cameraToMarkerVecMM))
	{
		return false;
	}

	convertOpenCVCameraRelativePoseToGLMMat(cameraToMarkerRot, cameraToMarkerVecMM, outApertureToMarkerXform);
	return true;
}

bool CalibrationPatternFinder_Aruco::estimateNewCalibrationPatternPose(glm::dmat4& outCameraToPatternXform)
{
	if (!m_hasCameraIntrinsics)
		return false;

	if (!findNewCalibrationPattern())
		return false;

	cv::Point2f boundingQuad[4];
	t_opencv_point2d_list imagePoints;
	t_opencv_pointID_list imagePointIDs;
	if (!fetchLastFoundCalibrationPattern(imagePoints, imagePointIDs, boundingQuad))
		return false;

	cv::Quatd cameraToMarkerRot;
	cv::Vec3d cameraToMarkerVecMM;
	if (!computeOpenCVCameraRelativeSquareMarkerTransform(m_cameraIntrinsics, imagePoints, m_markerData->markerLengthMM,
														  cameraToMarkerRot, cameraToMarkerVecMM))
	{
		return false;
	}

	convertOpenCVCameraRelativePoseToGLMMat(cameraToMarkerRot, cameraToMarkerVecMM, outCameraToPatternXform);
	return true;
}

bool CalibrationPatternFinder_Aruco::getCurrentCalibrationPattern(t_opencv_point2d_list& outImagePoints,
																  cv::Point2f outBoundingQuad[4]) const
{
	if (!areCurrentImagePointsValid())
		return false;

	// The marker's four corners are the bounding quad
	outBoundingQuad[0]= m_currentImagePoints[0];
	outBoundingQuad[1]= m_currentImagePoints[1];
	outBoundingQuad[2]= m_currentImagePoints[2];
	outBoundingQuad[3]= m_currentImagePoints[3];

	outImagePoints.clear();
	for (const auto& imagePoint : m_currentImagePoints)
	{
		outImagePoints.push_back(imagePoint);
	}

	return true;
}

bool CalibrationPatternFinder_Aruco::fetchLastFoundCalibrationPattern(t_opencv_point2d_list& outImagePoints,
																	  t_opencv_pointID_list& outImagePointIDs,
																	  cv::Point2f outBoundingQuad[4])
{
	// If it's a valid new location, append it to the board list
	if (getCurrentCalibrationPattern(outImagePoints, outBoundingQuad))
	{
		outImagePointIDs.clear();
		outImagePointIDs.push_back(m_markerData->desiredArucoId);

		// Remember the last valid captured points; only committed on capture
		// so overlay reads can't interfere with the min-separation check
		m_lastValidImagePoints= m_currentImagePoints;

		return true;
	}

	return false;
}

const std::vector<t_opencv_point2d_list>& CalibrationPatternFinder_Aruco::getDetectedMarkerCorners() const
{
	return m_markerData->markerCorners;
}

const std::vector<int>& CalibrationPatternFinder_Aruco::getDetectedMarkerIds() const
{
	return m_markerData->markerVisibleIds;
}
