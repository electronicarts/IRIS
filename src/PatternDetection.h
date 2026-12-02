//Copyright (C) 2023-2026 Electronic Arts, Inc.  All rights reserved.

#pragma once
#include "PhotosensitivityDetector.h"
#include <opencv2/core.hpp>
#include <fstream>
#include <string>
#include "iris/ScopeProfiler.h"
//Operators for OpenCV Types
template<>
struct std::hash<cv::Vec3f>
{
	std::size_t operator()(const cv::Vec3f& v) const noexcept
	{
		std::size_t h1 = std::hash<float>{}(v[0]);
		std::size_t h2 = std::hash<float>{}(v[1]);
		std::size_t h3 = std::hash<float>{}(v[2]);
		return h1 ^ (h2 << 1) ^ (h3 >> 1);
	}
};
struct PointHash {
	size_t operator()(const cv::Point& p) const {
		
		return std::hash<int>()(p.x) ^ (std::hash<int>()(p.y) << 1);
	}
};

struct PointEqual {
	bool operator()(const cv::Point& p1, const cv::Point& p2) const {
		return p1.x == p2.x && p1.y == p2.y;
	}
};
namespace iris
{
	class FrameData;
	class IFrameManager;
	class Configuration;
	class FourierTransform;
	struct IrisFrame;
	struct Result;
	struct PatternDetectionParams;

#ifdef _DEBUG
//#define DEBUG_PATTERN_DETECTION
#endif // _DEBUG
//#define DEBUG_PATTERN_DETECTION

#ifdef DEBUG_PATTERN_DETECTION
	static void showImg(const cv::Mat& src, const char* wName = "");
	static void showContours(const std::vector<std::vector<cv::Point>>& contours, const cv::Mat src, const char* winName = "Contours");
#define SHOW_IMG(mat, wName)	showImg(mat, wName)	
#define SHOW_CONTOURS(contours, mat, wName)	showContours(contours, mat, wName)	
#define DEBUG_FFT
#define DEBUG_IFFT
#define DEBUG_PATTERN_REGION
#define DEBUG_PATTERN_AREA
/*#define SIGNAL_DEBUG*/
#else
#define	SHOW_IMG(mat, wName)
#define SHOW_CONTOURS(contours, mat, wName)
#endif // !DEBUG_PATTERN_DETECTION 


class PatternDetection : public  PhotosensitivityDetector
{
public:
	PatternDetection(Configuration* configuration, const short& fps, const cv::Size& frameSize, IFrameManager* frameManager);

	//Checks a video frame for harmful patterns
	void checkFrame(const IrisFrame& irisFrame, const int& framePos, FrameData& data) override;

	//returns true if the video is not compliant to the pattern guidelines
	bool isFail() override;

	//sets the results of the pattern detection
	void setResult(Result& result) override;

	//sets the path where per-video result files (e.g. debug masks) are stored
	void SetResultsPath(const std::string& path) { m_resultsPath = path; }

	// Opens a CSV file and writes per-frame pattern metrics to it for every subsequent
	// checkFrame call. Can also be enabled automatically by setting the environment
	// variable IRIS_PATTERN_METRICS to the desired output file path.
	// Columns: frame,area,areaThreshold,nComponents,minStripes,lumDiff,lumDiffThreshold,harmful,patternFrameResult
	void EnableMetricsDump(const std::string& path);
	

private:
	

	struct Pattern
	{
		float area = 0.0f;
		int nComponents = 0; //stripes, circles, rectangles, etc
		float avgDarkLuminance = 0.0f; //average luminance of pattern dark components
		float avgLightLuminance = 0.0f; //average luminance of pattern light components
		float luminanceDifference = 0.0f; // Difference between lightest and darkest parts of the pattern
	};
	
	///<summary>
	//Find described peaks in signal returns an array with their indexes 
	// strongly based on scipys method https://github.com/scipy/scipy/blob/main/scipy/signal/_peak_finding_utils.pyx
	///</summary>
	///<param name = "indx"> vector of found peaks indexes </param>
	///<param name = "signal"> vector of signal values </param>
	///<param name = "prominence"> minimum prominence to validate peak  </param>
	///<param name = "heighth">  minimum heighth to validate peak </param>
	///<param name = "distance">  minimum distance between peaks </param>
	void findPeaks(std::vector<int>& indx, const std::vector<float> signal, float prominence , float heighth , float distance);
	
	///<summary>
	//Obtain frecuency bins for a signal of  agiven lenght , asumed samle rate is 1 
	//Strongly based on numpys method  https://github.com/numpy/numpy/blob/main/numpy/fft/_helper.py#L126
	///</summary>
	///<param name = "freqs">  vector of frecuency values from the input signal </param>
	///<param name = "signal"> the input signal </param>
	void getFreqs(std::vector<double>& freqs, std::vector<float> signal);
	
	///<summary>
	///Obtains peaks that show harmonics on the signal.
	/// Data is ordered to ensure only posible harmonic pair are checked.
	/// Frecuency f has a perfect harmonic at f' if f%f' = 0 but since perfect harmonics are hard to come by theres a precision threshold.
	/// We know harmonics of aour fundamental frecuency f will  always have a lower amplitude (intensity) than f. 
	///</summary>
	///<param name = "peaksIndex">  vector of all peaks indexes from the input signal </param>
	///<param name = "signal"> the input signal </param>
	///<returns> a vector with harmonic peaks indexes</returns>
	std::vector<int> getHarmonicPeaks(std::vector<int> &peaksIndex, std::vector<double> &signalsFrequencies);


	/// <summary>
	/// obtains parameters to perfom signal analysis and locate peaks.
	/// The first parameter , prominence describes how much the peak stands out form surrounding samples.
	/// The higher the prominence the larger the diference between peaks and surrounding area.
	/// Harmonics amplitude cescribes the smallest amplitude we would consider a harmonic.There may be tinnier peaks but
	/// those willmst likely be noise we dont want to analyse.
	/// PeakDsitante refer to the number of samples that separates one peak from the next.
	/// </summary>
	/// <param name="signal"></param>
	/// <param name="prominence"></param>
	/// <param name="harmonicAmplitude"></param>
	/// <param name="peakDistance"></param>
	/// <param name="lumFrame"></param>
	/// <param name="iFThresholded"></param>
	/// <param name="ft"></param>
	/// <param name="sigArr"></param>
	/// <returns> -1 if analysis should continue , 0.0 for blank frames and the area estimate for binary images </returns>
	float signalStatistics(cv::Mat& signal, float& prominence, float& harmonicAmplitude, float& peakDistance, const cv::Mat& lumFrame, cv::Mat& iFThresholded, FourierTransform ft, std::vector<float> &sigArr);

	/// <summary>
	/// Detects signal peaks and filters to obtain harmonics which it transforms into image coordinates.
	/// Using paramaters that can be estimated in signalStatistics(...) we can locate relevant peaks in our signal.
	/// These peaks are then filtered to check if any of them are harmonics of each other.
	/// Harmonic peaks then undergo a shift to change from signal index to image coordinates.
	/// </summary>
	/// <param name="signal"></param>
	/// <param name="prominence"></param>
	/// <param name="amplitude"></param>
	/// <param name="distance"></param>
	/// <param name="peaksIntsities"></param>
	/// <param name="peaksCoords"></param>
	/// <returns> -1 if analysis should continue , 0.0  for signals without harmonics </returns>
	float signalHarmonicAnalysis(std::vector<float>&signal, cv::Mat& shifteddft,float prominence, float amplitude , float distance, FourierTransform ft,std::vector<float> &peaksIntsities, std::unordered_map<cv::Point, float, PointHash, PointEqual> &peaksCoords);
	
	void checkFrameCount(FrameData& data);
	//detects a pattern in a video frame and returns the pattern info
	Pattern detectPattern(const IrisFrame& irisFrame, const int& framePos);

	//determines whether a video frame has a pattern or not
	float hasPattern(const IrisFrame irisFrame,const cv::Mat& luminanceFrame, cv::Mat& ift);
	
	//returns number of total components and creates masks for light and dark components
	int getPatternComponents(cv::Mat luminanceFrame, cv::Mat patternMask, cv::Mat& lightComponents, cv::Mat& darkComponents);
	
	// Adaptive thresholding fallback for component counting when global OTSU
	// fails to separate thin alternating stripes. Uses local neighborhood
	// thresholding which can better detect closely-spaced stripe patterns.
	int getPatternComponentsAdaptive(cv::Mat luminanceFrame, cv::Mat patternMask,
	                                  cv::Mat& lightComponents, cv::Mat& darkComponents);
	
	// Calculates average light and dark components and returns difference 
	float getPatternLumDiff(cv::Mat luminanceFrame, cv::Mat lightComponents, cv::Mat darkComponents, float& avgLightLum, float& avgDarkLum);
	//applies operations on the inverse Fourier transform to highlight the pattern area
	cv::Mat highlightPatternArea(cv::Mat& ift, const cv::Mat& luminanceFrame);
	
	//obtains the pattern region mask and the number of pattern components
	std::tuple<cv::Mat, int> getPatternRegion(cv::Mat& otsu, cv::Mat& luminanceFrame);
	
	//calculates the luminance of the pattern components
	void setPatternLuminance(Pattern& pattern, cv::Mat& patternRegion, const cv::Mat& luminance8UC, const cv::Mat& luminanceFrame);

	//obtains the contours of matrix
	std::vector<std::vector<cv::Point>> getContours(const cv::Mat& src);

	//contours that are bigger than the area threshold are moved to another Mat
	//as to avoid having pixels of the smaller contours
	cv::Mat moveBiggerContours(std::vector<std::vector<cv::Point>>& contours, cv::Mat& src);

	//returns the contour with the biggest area
	std::vector<cv::Point> getBiggestContour(const std::vector<std::vector<cv::Point>>& contours);

#ifndef DEBUG_PATTERN_REGION
	//obtains the contour of the pattern region and the number pattern components
	std::tuple<std::vector<cv::Point>, int> getPatternContour(const std::vector<std::vector<cv::Point>>& contours);

	//groups contours by shape
	std::tuple<std::vector<cv::Point>, int> getSimilarContours(const std::vector<std::vector<cv::Point>>& contours);
#else
	//same methods but the contourMat img is passed to show debug images
	std::tuple<std::vector<cv::Point>, int> getPatternContour(const std::vector<std::vector<cv::Point>>& contours,
		const cv::Mat& contourMat);
	std::tuple<std::vector<cv::Point>, int> getSimilarContours(const std::vector<std::vector<cv::Point>>& contours,
		const cv::Mat& contourMat);
#endif // DEBUG_PATTERN_REGION true

	struct Counter
	{
		void updateCurrent(bool add)
		{
			//Real-time only. If a big frame drop occurs
			if (count.empty())
			{
				count.emplace_back(add);
				current = add;
				return;
			}
			
			if (add)
			{
				count.emplace_back(count.back() + 1);
			}
			else
			{
				count.emplace_back(count.back());
			}

			current = count.back() - passed; 
		}

		void updatePassed()
		{
			passed = count.front();
			count.erase(count.begin());

			//Real-time only. If a big frame drop occurs
			if (count.empty())
			{
				passed = 0;
				current = 0;
			}
		}
		std::vector<int> count;
		int passed = 0;
		int current = 0;
	};

	PatternDetectionParams* m_params;
	IFrameManager* m_frameManager;
	Counter m_patternFrameCount;

	int m_frameTimeThresh;
	unsigned int m_patternFailFrames;

	// Pattern analysis throttle: run the expensive DFT pipeline on every Nth
	// frame and reuse a non-harmful assumption on skipped frames. Derived from
	// the temporal detection window so that at least a handful of frames are
	// still analysed per window (see constructor). Value 1 == analyse every
	// frame (used for low-fps sources such as the static image tests).
	int m_patternThrottleStride = 1;

	short m_fps;
	int m_safeArea;
	int m_frameSize;
	int m_thresholdArea; //20% of the frame size to check if there is a possible pattern
	int m_diffThreshold; //number of pixels that must have changed to continue the pattern detection flow
	bool m_isFail;
	int m_contourThreshArea;
	int m_managerIndx; //FrameManager vectors index
	std::string m_resultsPath;

	// Per-frame pattern metrics dump (see EnableMetricsDump)
	std::ofstream m_metricsFile;
	bool m_metricsEnabled = false;

	cv::Mat m_dilationElement;
	cv::Mat m_erosionElement;
	cv::Point centerPoint;
	cv::Size scaleSize; //downscale the video frame to this size if the resolutions is high enough


	//CONSTANTS AND THRESHOLDS 
	const float UPPER_HALF_PRECISSION_MODIFIER = 0.65;
	const float HALF_PRECISSION_MODIFIER = 0.55;
	const float MINIMUM_HIGH_THRESHOLD = 0.2;
	const int COLORSPACE_MAX_COLORS = 255;
	const float PERFECT_HARMONIC_PRECISSION_THRESHOLD = 0.000000005;
	const int BIT16_MAX = 65535;
	const float ROUND_DOWN = 0.95;
	const float  ROUND_UP = 1.05;

	// Colorfulness detection thresholds (HSV saturation statistics)
	const double COLORFUL_SATURATION_MEAN_THRESHOLD = 50.0;
	const double COLORFUL_SATURATION_STDDEV_THRESHOLD = 30.0;

	// Multiplier applied to minStripes to obtain the stricter stripe-count bar
	// required when a pattern is only detectable via the color-channel fallback
	// (i.e. invisible in luminance). Colorful UI logos/wordmarks tend to limp
	// just past minStripes across BGR/saturation channels; genuine colored
	// gratings clear this higher bar comfortably. See detectPattern().
	const float COLOR_FALLBACK_STRIPES_MULTIPLIER = 1.5f;

	// Minimum contour area as a fraction of the pattern mask area.
	// Contours smaller than this ratio are treated as OTSU segmentation noise.
	const float MIN_SIGNIFICANT_AREA_RATIO = 0.03f;

	// Light/dark component balance ratio below which the pattern is considered
	// imbalanced (not a true stripe pattern).
	const float COMPONENT_BALANCE_RATIO_THRESHOLD = 0.3f;

	// Divisor applied to determine "few colors" threshold from COLORSPACE_MAX_COLORS
	const int FEW_COLORS_DIVISOR = 10;

	// Maximum number of unique luminance values for an image to be treated as binary
	const int BINARY_IMAGE_MAX_COLORS = 3;

	// Relaxation divisor for peak-finding parameters in harmonic analysis
	const float PEAK_PARAM_RELAXATION_DIVISOR = 10.0f;

	// Divisor applied to harmonics minimum amplitude to obtain the smooth value
	const float SMOOTH_VALUE_DIVISOR = 100.0f;

	// Maximum shape similarity distance for grouping contours (cv::matchShapes)
	const double SHAPE_SIMILARITY_THRESHOLD = 0.7;

	// Minimum number of contours to use shape-grouping instead of biggest-contour
	const int MIN_CONTOURS_FOR_GROUPING = 5;

	// Normalization factor to convert 8-bit [0,255] channel to [0,1] float
	const double NORMALIZE_8BIT_TO_FLOAT = 1.0 / 255.0;

	// Peak-finding parameter divisors for testPatternArea (more aggressive than main path)
	const float TEST_PROMINENCE_DIVISOR = 4.0f;
	const float TEST_AMPLITUDE_DIVISOR = 2.55f;
	const float TEST_DISTANCE_DIVISOR = 3.5f;
// TEMPORARY FOR PATTERN AREA TESTING :) REMOVE LATER---------------------------------------------
public:
	float testPatternArea(  cv::Mat& luminanceFrame);
//-----------------------------------------------------------------------------------------------------
};

class FourierTransform
{
public:
	struct DftComponents;
	struct Peak;

	FourierTransform(cv::Point& center) : centerPoint(center) ,imgHeight(2*center.y), imgWidth(2*center.x){};
	

	DftComponents getPSD(const cv::Mat& psd);

	cv::Mat getPeaks(const cv::Mat& psd);



	void filterMagnitude(cv::Mat& peaks, cv::Mat& magnitude);

	cv::Mat getIFT(DftComponents dftComps);


	struct DftComponents
	{
		DftComponents(const cv::Mat& src)
		{
			magnitude = cv::Mat(src.rows, src.cols, CV_32FC1);
			phase = cv::Mat(src.rows, src.cols, CV_32FC1);
			powerSpectrum = cv::Mat(src.rows, src.cols, CV_32FC1);
		};

		cv::Mat phase, magnitude, powerSpectrum;
	};


	

	/// <summary>
	/// calculates the 2d fourrier transform of a matrix of values  
	/// </summary>
	/// <param name="mat">matrix over which the transform will be calculated</param>
	/// <returns></returns>
	void calculateDFT(cv::Mat& mat);

	/// <summary>
	/// get the magnitude of the input matrix
	/// </summary>
	/// <param name="mat"></param>
	/// <returns>the matrix magnitude</returns>
	cv::Mat getMagnitude(cv::Mat& mat);
	
	/// <summary>
	/// calculates the complex 2d fourrier transform of a matrix of values  
	/// </summary>
	/// <param name="src">input matrix</param>
	/// <returns> a matrix with the complex space of the spectrum</returns>
	cv::Mat getComplexDFT(const cv::Mat& src);

	DftComponents getDftComponents(cv::Mat& dft);
	
	

	//Shift 0 to the centre of the image 
	void fftShift(cv::Mat& src);

	
	///<summary>
	//Aligns  peak coordinates  with a shifted spectrum.
	// Will take signal indexes and obtain their location in a shifted spectrum image.
	///</summary>
	///<param name = "sdft"> shifted transform spectrum to check intensity values</param>
	///<param name = "peaksToRemove"> vector f peaks to be transformed into coordinates</param>
	///<param name = "peaksIntensity"> vector where peaks intensities will be stored </param>
	/// <returns>unordered map of shifted coordinates with their intesisty value</returns>
	std::unordered_map<cv::Point, float, PointHash, PointEqual> shiftPeakCoords(cv::Mat  sdft,std::vector<int> &peaksToRemove, std::vector<float>& peaksIntensity);
	
	///<summary>
	//Removes peaks respectiong near 0 hz frecuacies.Substitutes eligible peaks with   "smoothValue".
	//Will estimate an apropiate area of the image to modify  based on  each peak intesity and ensure the pixels affected 
	//by the circle it fills with "smoothValue" dont affect the centre of the spectrum which is crucial to obtain a decent 
	//reconstruction of our image.
	///</summary>
	///<param name = "peaksCoords"> maps of image coordinates with peaks to be cleaned with their intensities</param>
	///<param name = "patternIntensities"> vector of pattern peak intensities</param>
	///<param name = " sigMaximum"> maximum value of the entire signal </param>
	///<param name = "smoothValue"> value to clean peaks with </param>
	void cleanPattern(cv::Mat  &sfft, std::unordered_map<cv::Point, float, PointHash, PointEqual> &peaksCoords,std::vector<float> &patternIntensities ,const float &sigMaximum, const float &smoothValue);
	
	///<summary>
	//Uses distance maps to remove floating pixels from our pattern and returns estimated line distance.
	// A distance map is an image where each pixel holds the distance to the next empty pixel.This means that 
	// removing tiny values will get rid off noise and small dead pixels that may hang around after our absDiff
	// but it is less destructive than an erosion.
	///</summary>
	/// ///<param name="issft"> is modified to the return the mask </param>
	///<returns>pattern line width estimate <returns>
	float removeNoiseDM(cv::Mat &issft);

	///<summary>
	//User contour dectection to remove floating pixel from the image containing a pattern.
	// We perfomr an statistic analysis of the types of countours that make up our mask and 
	// if it is appropiate we remove the smallest ones to get rid of noise.
	///</summary>
	void removeNoiseCD(cv::Mat& issft);

	///<summary>
	//Use distance maps to fill dark pattern areas and get the full mask.
	//Now that we have a cleaner mask we can perform another distance transfor to obtain
	// a precise estimate of the size of our "gaps" (the dark part of the pattern) and perfom 
	// a dilation to "fill" those gaps to obtain a mask for the entire pattern not just the light areas.
	///</summary>
	///<param name="issft"> is modified to the return the mask with the biggest contour dilated</param>
	///<returns> the area of the biggest contour which should be the pattern area </returns> 
	float fillGaps(cv::Mat& issft, float  lineDistance);
	
	///<summary>
	//Uses clean pattern binary image to build a poligon around it and estimate its area
	///</summary>
	///<returns> estimate of the pattern area </returns>
	float patternPoligonArea(cv::Mat& issft);
	
	



private:


	void normalize(cv::Mat& src, float min, float max);
	const cv::Point& centerPoint;
	const int imgHeight;
	const int imgWidth;
	
	//Thresholds and constants 
	const int MINIMUM_PIXEL_RADIUS = 10;
	const int MAXIMUM_RELEVANT_PEAKS = 50; 
	const int RELEVANT_WIDTH_PROPORTION = 60;
	const float TINY_PRECISSION_MODIFIER = 1.25;
	const float LARGE_PRECISSION_MODIFIER = 1.75;
	const int BIT8_MAX = 255;
	const float NOISE_SIZE = 2.0;
	const float RADIUS_BUFFER = 1.5;
	const float CLOSE_RADIUS_MOD = 0.75;

	// Default maximum partition difference when denominator is zero in noise removal
	const float DEFAULT_MAX_PARTITION_DIFF = 100.0f;

	// Percentage threshold below which contour size differences indicate noise
	const float NOISE_DIFF_PERCENTAGE_THRESHOLD = 80.0f;

	// Minimum contour area similarity percentage to merge contours in fillGaps
	const float CONTOUR_MERGE_SIMILARITY_PERCENT = 30.0f;

	// Multiplier for center exclusion zone relative to maxRadius in cleanPattern
	const float CENTER_EXCLUSION_ZONE_MULTIPLIER = 2.0f;

	// Fallback radius multiplier when calculated radius is below MINIMUM_PIXEL_RADIUS
	const int MIN_RADIUS_FALLBACK_MULTIPLIER = 3;

	// Offset added to noise area partition index in removeNoiseCD
	const int NOISE_AREA_INDEX_OFFSET = 4;

	// Maximum valid noise area partition index in removeNoiseCD
	const int MAX_NOISE_AREA_INDEX = 19;

	// Radius of the center mask circle used to exclude DC component in filterMagnitude
	const int CENTER_MASK_RADIUS = 5;


	
	

};

}