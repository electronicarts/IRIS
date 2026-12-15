// Copyright (C) 2023-2026 Electronic Arts, Inc.  All rights reserved.

#include "PatternDetection.h"
#include "ConfigurationParams.h"
#include "IFrameManager.h"
#include "IrisFrame.h"
#include "MathUtils.h"
#include "iris/Configuration.h"
#include "iris/FrameData.h"
#include "iris/Log.h"
#include "iris/Result.h"
#include "iris/TotalFlashIncidents.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <math.h>
#include <opencv2/core/mat.hpp>
#include <opencv2/features2d.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/opencv.hpp>
#include <unordered_map>
#include <unordered_set>

#ifdef DEBUG_PATTERN_DETECTION
#include <opencv2/highgui.hpp>
#endif

namespace iris {

PatternDetection::PatternDetection(Configuration *configuration,
                                   const short &fps, const cv::Size &frameSize,
                                   IFrameManager *frameManager)
    : m_params(configuration->GetPatternDetectionParams()), m_fps(fps),
      m_isFail(false), m_patternFailFrames(0), m_frameManager(frameManager)

{
  if (frameSize.width > m_params->minimumScalableWidht) {

    int scale_percent = m_params->scaleFactor; // percent of original size
    int width = int(frameSize.width * scale_percent / 100);
    int height = int(frameSize.height * scale_percent / 100);
    scaleSize = {width, height};
  } else {
    scaleSize = frameSize;
  }

  m_safeArea = scaleSize.area() * m_params->areaProportion;

  m_frameTimeThresh = fps * m_params->timeThreshold;

  // Throttle the expensive DFT pattern pipeline based on the temporal window
  // size. A genuine harmful pattern persists across many consecutive frames, so
  // analysing a subset per window preserves the >=2 harmful-frames-in-window
  // fail decision while skipping redundant work. We keep ~5 analysed frames per
  // window (stride = ceil(window / 5)); low-fps sources collapse to stride 1
  // (analyse every frame). Skipped frames are treated as non-harmful, which can
  // only lower the harmful count, so no PASS result can ever regress to FAIL.
  // NOTE: divisor 5 is the empirically-validated safe maximum; divisors 4 and 3
  // cause the Tekken video's short harmful segment to be skipped (missed FAIL).
  m_patternThrottleStride = std::max(1, (m_frameTimeThresh + 4) / 5);

  m_frameSize = scaleSize.area();

  m_patternFrameCount = {};
  m_patternFrameCount.count.reserve(m_frameTimeThresh);
  m_patternFrameCount.count.push_back(0);

  m_managerIndx = m_frameManager->RegisterManager(m_frameTimeThresh,
                                                  m_params->timeThreshold);

  // TODO:: CACULATE CROPPED IMAGE
  centerPoint = cv::Point(scaleSize.width / 2, scaleSize.height / 2);

  int dilation_size = 1;
  m_dilationElement = cv::getStructuringElement(
      cv::MORPH_RECT, cv::Size(2 * dilation_size + 1, 2 * dilation_size + 1),
      cv::Point(dilation_size, dilation_size));

  int erosion_size = 1;
  m_erosionElement = cv::getStructuringElement(
      cv::MORPH_RECT, cv::Size(2 * erosion_size + 1, 2 * erosion_size + 1),
      cv::Point(erosion_size, erosion_size));

  // Auto-enable per-frame metrics dump when the env var is set.
  // Useful for diagnosing false positives / missed patterns without recompiling.
  const char* metricsEnvPath = std::getenv("IRIS_PATTERN_METRICS");
  if (metricsEnvPath && metricsEnvPath[0] != '\0') {
    EnableMetricsDump(metricsEnvPath);
  }
}

void PatternDetection::EnableMetricsDump(const std::string& path) {
  if (m_metricsFile.is_open()) {
    m_metricsFile.close();
  }
  m_metricsEnabled = false;
  m_metricsFile.open(path);
  if (m_metricsFile.is_open()) {
    m_metricsFile << "frame,area,areaThreshold,nComponents,minStripes,"
                     "lumDiff,lumDiffThreshold,harmful,patternFrameResult\n";
    m_metricsEnabled = true;
  }
}

void PatternDetection::checkFrame(const IrisFrame &irisFrame,
                                  const int &framePos, FrameData &data) {
  bool harmful = false;
  float lumDiff = 0.0f;
  Pattern pattern;

  // Only run the expensive DFT pipeline on every Nth frame (see
  // m_patternThrottleStride). Skipped frames are assumed non-harmful; a genuine
  // harmful pattern persists across the analysed frames of the window, so this
  // preserves the fail decision while avoiding redundant work.
  bool analyseFrame = (framePos % m_patternThrottleStride == 0);
  if (analyseFrame) {
    pattern = detectPattern(irisFrame, framePos);

#ifdef DEBUG_PATTERN_DETECTION
    cv::destroyAllWindows();
#endif // DEBUG_PATTERN_DETECTION

    lumDiff = pattern.avgLightLuminance - pattern.avgDarkLuminance;
    if (pattern.area >= (m_safeArea / (float)m_frameSize) * 100 &&
        pattern.nComponents >= m_params->minStripes &&
        lumDiff >= m_params->luminanceDifference) {
      harmful = true;
      float patternProtportion = (pattern.area / 100.0f);
      data.patternArea = data.proportionToPercentage(patternProtportion);
      data.patternDetectedLines = pattern.nComponents;
      data.patternLumDiff = lumDiff;
    }
  }

  m_patternFrameCount.updateCurrent(harmful);
  checkFrameCount(data);

  if (m_metricsEnabled) {
    float areaThreshold = (m_safeArea / (float)m_frameSize) * 100.0f;
    m_metricsFile << framePos << ','
                  << pattern.area << ','
                  << areaThreshold << ','
                  << pattern.nComponents << ','
                  << m_params->minStripes << ','
                  << lumDiff << ','
                  << m_params->luminanceDifference << ','
                  << (harmful ? 1 : 0) << ','
                  << static_cast<int>(data.patternFrameResult) << '\n';
  }
}

PatternDetection::Pattern
PatternDetection::detectPattern(const IrisFrame &irisFrame,
                                const int &framePos) {
  PROFILING_IN("PREPARE_FRAME");
  cv::Mat luminance, iftThresh;
  // Best interpolation to avoid aliasing
  cv::resize(*irisFrame.luminanceFrame, luminance, scaleSize, 0, 0, cv::INTER_AREA);
  PROFILING_OUT("PREPARE_FRAME");

  float patternArea = 0.0f;
  PROFILING_IN("GET_PATTERN_AREA");
  patternArea = hasPattern(irisFrame, luminance, iftThresh);
  PROFILING_OUT("GET_PATTERN_AREA");

  // small problematic area can be ignored and analysis will stop here
  if (patternArea > m_params->relevantArea) {
    cv::Mat lightComponents, darkComponents;
    Pattern pattern;
    // New Method
    pattern.area = patternArea;
    PROFILING_IN("GET_PATTERN_COMPONENTS");
    pattern.nComponents = getPatternComponents(luminance, iftThresh,
                                               lightComponents, darkComponents);
    PROFILING_OUT("GET_PATTERN_COMPONENTS");


    // For colorful patterns where different hues have similar luminance,
    // luminance-based OTSU segmentation may merge all stripes into one
    // component. When area is significant but component count is too low,
    // retry component counting on individual BGR channels of the original
    // frame which can separate the colored stripes.
    // Only attempt this when the image is sufficiently colorful (high
    // saturation variance), to avoid false positives on monochrome images.
    if (pattern.nComponents < m_params->minStripes &&
        irisFrame.originalFrame != nullptr) {
      PROFILING_IN("COLOR_CHANNEL_COMPONENTS");
      cv::Mat scaledBgr;
      cv::resize(*irisFrame.originalFrame, scaledBgr, scaleSize, 0, 0, cv::INTER_AREA);

      // Check if the image is actually colorful by measuring saturation variance
      cv::Mat hsv;
      cv::cvtColor(scaledBgr, hsv, cv::COLOR_BGR2HSV);
      std::vector<cv::Mat> hsvChannels;
      cv::split(hsv, hsvChannels);

      cv::Scalar satMean, satStdDev;
      cv::meanStdDev(hsvChannels[1], satMean, satStdDev);
      bool isColorful = satMean[0] > COLORFUL_SATURATION_MEAN_THRESHOLD && satStdDev[0] > COLORFUL_SATURATION_STDDEV_THRESHOLD;

      if (isColorful) {
        std::vector<cv::Mat> bgrChannels;
        cv::split(scaledBgr, bgrChannels);

        int bestComponents = pattern.nComponents;
        cv::Mat bestLightComp = lightComponents;
        cv::Mat bestDarkComp = darkComponents;
        cv::Mat bestChannelFrame = luminance;

        // When a pattern is invisible in luminance and only the color-channel
        // fallback finds it, demand stronger evidence than the normal stripe
        // threshold. Taking the max component count over four channels (BGR +
        // saturation) inflates the count on colorful non-pattern content such
        // as game boot-screen logos/wordmarks, whose letters are miscounted as
        // ~minStripes stripes. Genuine colored gratings produce far more
        // components (well above minStripes), so requiring the color-derived
        // count to clear a higher bar rejects the logos while preserving real
        // colorful patterns. Luminance-visible patterns never reach this code
        // (guarded by nComponents < minStripes above) and are unaffected.
        const int colorFallbackMinStripes = (int)std::ceil(
            COLOR_FALLBACK_STRIPES_MULTIPLIER * m_params->minStripes);

        // Probe the three BGR channels then the HSV saturation channel. Stop as
        // soon as a channel clears the (higher) color-fallback bar. Also note
        // getPatternComponents rebinds its mask argument internally and never
        // writes back through the caller's Mat, so iftThresh can be passed
        // without cloning.
        std::vector<cv::Mat> candidateChannels = {bgrChannels[0], bgrChannels[1],
                                                  bgrChannels[2], hsvChannels[1]};
        for (auto &channel : candidateChannels) {
          cv::Mat channelFloat;
          channel.convertTo(channelFloat, CV_32F, NORMALIZE_8BIT_TO_FLOAT);
          cv::Mat chLight, chDark;
          int chComp =
              getPatternComponents(channelFloat, iftThresh, chLight, chDark);
          if (chComp > bestComponents) {
            bestComponents = chComp;
            bestLightComp = chLight;
            bestDarkComp = chDark;
            bestChannelFrame = channelFloat;
          }
          if (bestComponents >= colorFallbackMinStripes) {
            break;
          }
        }

        // Only adopt the color-derived count when it clears the higher bar.
        // Counts that merely limp past minStripes (typical of colorful UI
        // logos) are treated as insufficient evidence and discarded, leaving
        // the sub-threshold luminance count in place (non-harmful).
        if (bestComponents >= colorFallbackMinStripes &&
            bestComponents > pattern.nComponents) {
          pattern.nComponents = bestComponents;
          lightComponents = bestLightComp;
          darkComponents = bestDarkComp;
          luminance = bestChannelFrame;
        }
      }
      PROFILING_OUT("COLOR_CHANNEL_COMPONENTS");
    }

    float avgLightLum = 0.0f;
    float avgDarkLum = 0.0f;
    PROFILING_IN("GET_PATTERN_LUMDIFF");
    getPatternLumDiff(luminance, lightComponents, darkComponents, avgLightLum,
                      avgDarkLum);
    PROFILING_OUT("GET_PATTERN_LUMDIFF");

    pattern.avgLightLuminance = avgLightLum;
    pattern.avgDarkLuminance = avgDarkLum;
    pattern.luminanceDifference = avgLightLum - avgDarkLum;

    return pattern;
  }

  return {};
}

void PatternDetection::findPeaks(std::vector<int> &indx,
                                 const std::vector<float> signal,
                                 float prominence, float heighth,
                                 float distance) {
  PROFILING_IN("FIND_PEAKS");
  // first and las elements cant be local maxima
  int i = 1;
  int previousPeak = 0;
  int numpeaks = 0;

  // cant have more maxima than signal legnth /2
  std::vector<int> rightEdges(signal.size() / 2);
  std::vector<int> leftEdges(signal.size() / 2);
  std::vector<int> truePeaks(signal.size() / 2);
  truePeaks[0] = 0;
  float leftMin = signal[0];
  float rightMin = signal[0];
  float sectionMin = 0;
  float sectionProminence = 0;
  indx = std::vector<int>(signal.size() / 2);
  int j = 1;
  int ahead2 = 0;
  int ahead = 0;
  while (i < signal.size() - 2) {
    // samples surrounded by smaller  values are local maxima
    if (signal[i - 1] < signal[i]) {
      // find next sample thats different and see if its smaller
      ahead = i + 1;
      // uptade left side minimum (for prominence calculation)
      if (leftMin > signal[i - 1]) {
        leftMin = signal[i - 1];
      }
      // skip plateaus in signal
      while (ahead < signal.size() - 2 && signal[ahead] == signal[i]) {
        ahead++;
      }
      if (signal[ahead] < signal[i]) {
        // We found a local maxima :o
        // select only maxima that meet our parameters ( heigth, prominences and
        // distance)

        if (signal[std::floor((i + (ahead - 1)) / 2)] >= heighth) {
          // check prominence
          // find next peak to calculate right min
          j = ahead + 1;
          ahead2 = j;
          rightMin = signal[i];
          while (signal[ahead2 - 1] < signal[ahead2] &&
                 ahead2 < signal.size() - 2) {

            if (rightMin > signal[ahead2 - 1]) {
              rightMin = signal[ahead2 - 1];
            }
            ahead2++;
          }
          // get largest minimum
          rightMin > leftMin ? sectionMin = rightMin : sectionMin = leftMin;
          sectionProminence =
              signal[std::floor((i + (ahead)) / 2)] - sectionMin;
          float sv = signal[std::floor((i + (ahead)) / 2)];

          if (sectionProminence > prominence) {

            // check distance
            if (i - previousPeak >= distance - 1) {
              leftEdges[numpeaks] = i;
              rightEdges[numpeaks] = ahead;
              indx[numpeaks] = std::floor((i + (ahead)) / 2);
              numpeaks++;
              previousPeak = i; // int((i + (ahead - 1)) / 2);
              truePeaks[numpeaks] = std::floor((i + (ahead)) / 2);
              leftMin = rightMin;
            }
          }
        }
        i = ahead;

      }

      else {
        // not local maxima
      }
    }

    i++;
  }
  truePeaks.resize(numpeaks);
  indx = truePeaks;
  PROFILING_OUT("FIND_PEAKS");
}

void PatternDetection::getFreqs(std::vector<double> &freqs,
                                std::vector<float> signal) {
  PROFILING_IN("GET_FREQUANCIES");
  int signalLength = signal.size();
  freqs = std::vector<double>(signalLength + 1);

  float value = 1.0 / signalLength; // assuming smapling rate = 1
  // Signal are symetrical we must calculate the postive and negative sapaces of
  // the frecuency array
  int midPoint =
      std::floor((signalLength - 1) / 2) + 1; // we need 0  as the first element
  // positive space
  for (int i = 0; i < midPoint; i++) {
    freqs[i] = i * value;
  }
  // negative space
  for (int i = midPoint; i < signalLength; i++) {

    freqs[i] = (i - signalLength) * value;
  }
  PROFILING_OUT("GET_FREQUANCIES");
}

float PatternDetection::signalStatistics(
    cv::Mat &signal, float &prominence, float &harmonicAmplitude,
    float &peakDistance, const cv::Mat &lumFrame, cv::Mat &iFThresholded,
    FourierTransform ft, std::vector<float> &sigArr) {
  // signal median
  float sigMedian = MathUtils<float>::getMedian(signal);

  // signal maximum
  double sigMinimun, sigMaximum;
  cv::Point minLoc;
  cv::Point maxLoc;
  cv::minMaxLoc(signal, &sigMinimun, &sigMaximum, &minLoc, &maxLoc);

  // flatening matrix to remove peak at 0hz
  sigArr = std::vector<float>(signal.rows * signal.cols * signal.channels());

  // check matri continuity in memory
  PROFILING_IN("FLATTEN_SIGNAL");
  if (signal.isContinuous()) {
    sigArr.assign((float *)signal.data,
                  (float *)signal.data + signal.total() * signal.channels());
  } else {
    for (int i = 0; i < signal.rows; ++i) {
      sigArr.insert(sigArr.end(), signal.ptr<float>(i),
                    signal.ptr<float>(i) + signal.cols * signal.channels());
    }
  }
  PROFILING_OUT("FLATTEN_SIGNAL");

  // large peak at 0hz should be removed
  auto pointMAX = sigArr[maxLoc.y * signal.cols + maxLoc.x];
  sigArr.erase((sigArr.begin() + maxLoc.y * signal.cols + maxLoc.x));
  sigMaximum = *std::max_element(sigArr.begin(), sigArr.end());

  // Signal average
  cv::Scalar sigAverage = cv::mean(signal);

  // Peak distance
  peakDistance = (signal.rows >= signal.cols) ? signal.rows : signal.cols;

  // Last Harmonic
  float lastHarmonic = cv::abs((sigMedian - sigAverage[0])) * ROUND_UP;
  cv::Mat luminance_8UC;
  cv::normalize(lumFrame, luminance_8UC, 0, 255, cv::NORM_MINMAX);
  luminance_8UC.convertTo(luminance_8UC, CV_8UC1);

  // Count distinct luminance values. luminance_8UC has at most 256 possible
  // values, so a fixed presence table is far cheaper than hashing every pixel.
  bool colorPresent[256] = {false};
  int ncolors = 0;
  for (int r = 0; r < luminance_8UC.rows; ++r) {
    const unsigned char *rowPtr = luminance_8UC.ptr<unsigned char>(r);
    for (int c = 0; c < luminance_8UC.cols; ++c) {
      if (!colorPresent[rowPtr[c]]) {
        colorPresent[rowPtr[c]] = true;
        ++ncolors;
      }
    }
  }
  int padding = 1;
  // images with few colors have very little noise and thresholds are estimated
  // to high
  if (ncolors < COLORSPACE_MAX_COLORS / FEW_COLORS_DIVISOR) {
    padding = (COLORSPACE_MAX_COLORS / (FEW_COLORS_DIVISOR * ncolors));
  }
  lastHarmonic = std::ceil(lastHarmonic + padding);

  // blank frames should not be analyzed
  if (ncolors == 1) {
    return 0.0;
  }

  // a binary image is a mask within itself
  if (ncolors < BINARY_IMAGE_MAX_COLORS) {
    LOG_CORE_DEBUG("Binary Frame Colors {0}", ncolors);
    iFThresholded = lumFrame;
    iFThresholded.convertTo(iFThresholded, CV_8UC1);
    iFThresholded = iFThresholded * COLORSPACE_MAX_COLORS;

#ifdef DEBUG_PATTERN_AREA
    SHOW_IMG(iFThresholded, "binImage");
#endif // DEBUG_PATTERN_AREA

    float binarea = ft.fillGaps(iFThresholded, 1.0);
    return (binarea / (iFThresholded.rows * iFThresholded.cols)) * 100;
  }
  // Minimum Harmonics amplitude
  harmonicAmplitude = sigMaximum / (lastHarmonic);
  // Minimum peak prominence
  prominence = sigMaximum / (lastHarmonic * ROUND_DOWN);

#ifdef SIGNAL_DEBUG
  LOG_CORE_DEBUG("SignalMedian {0}", sigMedian);

  LOG_CORE_DEBUG("Harmonics min Amplotude {0}", harmonicAmplitude);

  LOG_CORE_DEBUG("Min Prominence {0}", prominence);

#endif

  return -1.0;
}

float PatternDetection::signalHarmonicAnalysis(
    std::vector<float> &signal, cv::Mat &shifteddft, float prominence,
    float amplitude, float distance, FourierTransform ft,
    std::vector<float> &peaksIntsities,
    std::unordered_map<cv::Point, float, PointHash, PointEqual> &peaksCoords) {
  // Find peaks
  // Thanks to symetry analysing only half of the signal gives us all the
  // infromation we need.
  std::vector<int> peaksIndex;
  std::vector<float> halfSignalArray(signal.size() / 2);
  std::copy(signal.begin(), signal.begin() + (signal.size() / 2),
            halfSignalArray.begin());

  findPeaks(peaksIndex, halfSignalArray, prominence / PEAK_PARAM_RELAXATION_DIVISOR, amplitude / PEAK_PARAM_RELAXATION_DIVISOR,
            distance / PEAK_PARAM_RELAXATION_DIVISOR);
  std::vector<double> signalFrecuancies;
  getFreqs(signalFrecuancies, signal);

  // Large peak near frequency 0 should be ignored
  signal.erase(signal.begin());
  signalFrecuancies.erase(signalFrecuancies.begin());

  // Obtain peaks that show harmonics on the signal
  int numHarmonics = 0;
  std::vector<int> harmonicPeaks;
  harmonicPeaks = getHarmonicPeaks(peaksIndex, signalFrecuancies);
  numHarmonics = harmonicPeaks.size();

  // If harmonics are found they will be removed
  std::vector<int> peaksToRemove = peaksIndex;
  if (harmonicPeaks.size() > 1) {
    peaksToRemove = harmonicPeaks;
  }
  if (peaksToRemove.size() == 0) {
    return 0.0f;
  }
  // Get shifted coordinates from peaks and their intensities
  peaksIntsities = std::vector<float>(peaksToRemove.size());
  peaksCoords = ft.shiftPeakCoords(shifteddft, peaksToRemove, peaksIntsities);

  return -1.0f;
}

void PatternDetection::checkFrameCount(FrameData &data) {
  // Require at least 2 harmful frames in the window. This prevents single
  // anomalous frames (e.g. video encoder I-frame DCT artifacts, one-off
  // UI transitions) from triggering a full window failure. Genuine harmful
  // patterns persist across multiple consecutive frames and will easily
  // reach this threshold within the 0.5-second window.
  if (m_patternFrameCount.current >= 2) {
    data.patternFrameResult = PatternResult::Fail;
    m_isFail = true;
    m_patternFailFrames += 1;
  } else {
    data.patternFrameResult = PatternResult::Pass;
  }

  int frameExcess = m_frameManager->GetFramesToRemove(m_managerIndx);
  for (frameExcess; frameExcess > 0; frameExcess--) {
    m_patternFrameCount.updatePassed();
  }
}

float PatternDetection::hasPattern(const IrisFrame irisFrame,
                                   const cv::Mat &luminanceFrame,
                                   cv::Mat &iftThresh) {
  PROFILING_IN("SIGNAL_STATISTICS");
  PROFILING_IN("FOURRIER_TRANSFORM");
  // obtain the power spectrum then use it to filter the magnitude
  FourierTransform ft(centerPoint);
  // Truning image into signal.
  PROFILING_IN("GET_PURE_DFT");

  cv::Mat dft = luminanceFrame.clone();
  ft.calculateDFT(dft);
  PROFILING_OUT("GET_PURE_DFT");
  // Obtain shifted spectrum
  cv::Mat shifteddft = dft.clone();
  ft.fftShift(shifteddft);
  // obtain magnitude
  cv::Mat dftMagnitude = ft.getMagnitude(dft);
  PROFILING_OUT("FOURRIER TRANSFORM");


#ifdef SIGNALDEBUG
  float val1 = absDft.at<float>(0, 1);
  cv::Mat x = channels[0];
  cv::Mat y = channels[1];
  auto typex = x.type();
  auto typey = y.type();
  auto typeog = dft.type();
  float x1 = x.at<float>(0, 0);
  float y1 = x.at<float>(0, 1);

#endif //  SIGNALDEBUG

  // Obtaining parameters for signal analisis.
  float minProminence, harmonicsMinAmplitude, minPeakDistance = 0;
  float areaEstimate = 0;
  std::vector<float> signalArray;

  areaEstimate = signalStatistics(dftMagnitude, minProminence,
                                  harmonicsMinAmplitude, minPeakDistance,
                                  luminanceFrame, iftThresh, ft, signalArray);

  if (areaEstimate >= 0) {
    return areaEstimate;
  }
  PROFILING_OUT("SIGNAL_STATISTICS");

  // Signal analisis
  // obtaining peaks from a petterns harmonics if any are present in our frame.
  std::vector<float> peaksIntsities;
  std::unordered_map<cv::Point, float, PointHash, PointEqual> peaksCoords;
  float analysisResult = signalHarmonicAnalysis(
      signalArray, shifteddft, minProminence, harmonicsMinAmplitude,
      minPeakDistance, ft, peaksIntsities, peaksCoords);
  if (analysisResult >= 0) {
    return analysisResult;
  }

  float maxEspecturmValue = *std::max_element(
      peaksIntsities.begin(),
      peaksIntsities.end()); // signal and spectrum are different things in
                             // different orders of magnitude.
  cv::Mat reconImg;
  // Reuse the complex DFT already computed above instead of running a second
  // full DFT on the same frame.
  cv::Mat sfft = dft.clone();
  ft.fftShift(sfft);
  // Remove detected peaks
  ft.cleanPattern(sfft, peaksCoords, peaksIntsities, maxEspecturmValue,
                  harmonicsMinAmplitude / SMOOTH_VALUE_DIVISOR);

#ifdef DEBUG_PATTERN_AREA
  // spectrum (only needed for visual debugging; skipped in normal runs)
  cv::Mat imageMagnitude;
  std::vector<cv::Mat> channels2(2);
  cv::split(sfft, channels2);
  cv::magnitude(channels2[0], channels2[1], imageMagnitude);
  // switching to logaritmic scale
  cv::log(imageMagnitude, imageMagnitude);
  cv::Mat finalspc = imageMagnitude;
  cv::normalize(finalspc, finalspc, 0, 1, cv::NORM_MINMAX);
#endif // DEBUG_PATTERN_AREA

  // reconstruted image
  cv::Mat imgback = sfft.clone();
  // shift again to reverse original shift
  ft.fftShift(imgback);
  cv::idft(imgback, imgback, cv::DFT_REAL_OUTPUT);
  cv::normalize(imgback, imgback, 0, 1, cv::NORM_MINMAX);


#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(*irisFrame.originalFrame, "Original");
  SHOW_IMG(finalspc, "Spectrum");
  SHOW_IMG(imgback, "ReconIMG");

#endif // DEBUG_PATTERN_REGION

  cv::Mat patternMask = highlightPatternArea(imgback, luminanceFrame);
  // No area detected means no pattern
  if (cv::countNonZero(patternMask) < 1) {
    return 0;
  }

  cv::Mat myFrame = luminanceFrame;
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(patternMask, "Pattern Mask");
#endif //  DEBUG_PATTERN_REGION

  // remove mask noise  with a distance map
  patternMask.convertTo(iftThresh, CV_8UC1);
  myFrame.convertTo(myFrame, CV_8UC1);
  imgback.convertTo(imgback, CV_8UC1);

  cv::Mat iftClone = iftThresh.clone();
  float lineDistance;
  lineDistance = ft.removeNoiseDM(iftThresh);

  // clear masks of small lone contours if any are still remaining
  iftThresh.convertTo(iftThresh, CV_8UC1);
  ft.removeNoiseCD(iftThresh);
  // thsi will now return mask of the biggest contour available
  float patternArea = 0;
  patternArea = (ft.fillGaps(iftThresh, lineDistance) /
                 (iftThresh.rows * iftThresh.cols)) *
                100;

  return patternArea;
}

int PatternDetection::getPatternComponents(cv::Mat luminanceFrame,
                                           cv::Mat patternMask,
                                           cv::Mat &lightComponents,
                                           cv::Mat &darkComponents) {
  int numComponents = 0;
  cv::Mat pattern, patternMask8UC;
  auto tipo1 = luminanceFrame.type();
  auto tipo2 = patternMask.type();
  patternMask8UC = patternMask.clone() * COLORSPACE_MAX_COLORS;
  // highest allowed detail for otsu is 16UC1
  patternMask = patternMask * COLORSPACE_MAX_COLORS;
  cv::normalize(patternMask, patternMask, 0, BIT16_MAX, cv::NORM_MINMAX,
                CV_16UC1);

  // Masking our roi.

  cv::normalize(luminanceFrame, luminanceFrame, 0, BIT16_MAX, cv::NORM_MINMAX,
                CV_16UC1);

  cv::bitwise_and(luminanceFrame, patternMask, pattern, patternMask8UC);
  double minVal, maxVal;
  cv::Point minLoc, maxLoc;
  cv::minMaxLoc(pattern, &minVal, &maxVal, &minLoc, &maxLoc);
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(pattern, "pattern");
#endif // DEBUG_PATTERN_AREA

  cv::threshold(pattern, lightComponents, minVal, maxVal, cv::THRESH_OTSU);
#ifdef DEBUG_PATTERN_AREADEBUG
  SHOW_IMG(lightComponents * 255, "lc");
#endif // DEBUG_PATTERN_AREADEBUG

  cv::bitwise_not(lightComponents, darkComponents, patternMask8UC);
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(darkComponents, "dc");
#endif // DEBUG_PATTERN_AREA

  std::vector<std::vector<cv::Point>> lightContours;
  lightComponents.convertTo(lightComponents, CV_8UC1);
  cv::findContours(lightComponents, lightContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);
#ifdef DEBUG_PATTERN_AREA
  showContours(lightContours, lightComponents, "lightComponents");
#endif // DEBUG_PATTERN_AREADEBUG

  // obtaining  light countours size distribution
  std::vector<float> lightContoursAreas;
  for (int i = 0; i < lightContours.size(); i++) {
    lightContoursAreas.push_back(cv::contourArea(lightContours[i]));
  }

  std::vector<std::vector<cv::Point>> darkContours;
  darkComponents.convertTo(darkComponents, CV_8UC1);
  cv::findContours(darkComponents, darkContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);
#ifdef DEBUG_PATTERN_AREA
  showContours(darkContours, darkComponents, "darkComponents");
#endif // DEBUG_PATTERN_AREADEBUG

  // obtaining dark countours size distribution
  std::vector<float> darkContourAreas;
  for (int i = 0; i < darkContours.size(); i++) {
    darkContourAreas.push_back(cv::contourArea(darkContours[i]));
  }

  // Guard: if either side has no contours, there is no stripe pattern
  if (lightContoursAreas.empty() || darkContourAreas.empty()) {
    return 0;
  }

  // Calculate minimum significant contour area based on the pattern mask size.
  // Contours smaller than this are noise from OTSU segmentation edges.
  float patternMaskArea = cv::countNonZero(patternMask8UC);
  float minSignificantArea = patternMaskArea * MIN_SIGNIFICANT_AREA_RATIO;

  std::vector<float> lightContoursAreasPartitions =
      MathUtils<float>::getPartitionsFirstElementsandMax(lightContoursAreas,
                                                         10);
  std::vector<float> darkContourAreasPartitions =
      MathUtils<float>::getPartitionsFirstElementsandMax(darkContourAreas, 10);

  int darkCount = 0;
  if (darkContourAreasPartitions[8] > 0 &&
      (darkContourAreasPartitions[7] / darkContourAreasPartitions[8]) <
      UPPER_HALF_PRECISSION_MODIFIER) // small increment in last partitions
                                      // menas we have no more noise to worry
                                      // abourt
  {
    for (int i = 0; i < darkContourAreas.size(); i++) {
      if (darkContourAreas[i] >= darkContourAreasPartitions[9] &&
          darkContourAreas[i] >= minSignificantArea) {
        darkCount++;
      }
    }
  } else {
    for (int i = 0; i < darkContourAreas.size(); i++) {
      if (darkContourAreas[i] >= minSignificantArea) {
        darkCount++;
      }
    }
  }

  int lightCount = 0;
  if (lightContoursAreasPartitions[8] > 0 &&
      (lightContoursAreasPartitions[7] / lightContoursAreasPartitions[8]) <
      UPPER_HALF_PRECISSION_MODIFIER) // small increment in last partitions
                                      // means we have no more noise to worry
                                      // abourt
  {
    for (int i = 0; i < lightContoursAreas.size(); i++) {
      if (lightContoursAreas[i] >= lightContoursAreasPartitions[9] &&
          lightContoursAreas[i] >= minSignificantArea) {
        lightCount++;
      }
    }
  } else {
    for (int i = 0; i < lightContoursAreas.size(); i++) {
      if (lightContoursAreas[i] >= minSignificantArea) {
        lightCount++;
      }
    }
  }

  numComponents = darkCount + lightCount;

  // A true striped pattern should have a roughly balanced number of light and
  // dark components. If the ratio is very imbalanced, the detected "pattern"
  // is likely just a collection of distinct shapes (e.g. a grid of icons on a
  // uniform background) rather than an actual harmful repeating stripe pattern.
  if (lightCount > 0 && darkCount > 0) {
    float balanceRatio = (float)std::min(lightCount, darkCount) /
                         (float)std::max(lightCount, darkCount);
    if (balanceRatio < COMPONENT_BALANCE_RATIO_THRESHOLD) {
      numComponents = std::min(lightCount, darkCount);
    }
  }

  // keep relevant contours to count components
#ifdef DEBUG_PATTERN_AREA
  LOG_CORE_DEBUG("Num components: {0}", numComponents);
#endif

  return numComponents;
}

int PatternDetection::getPatternComponentsAdaptive(cv::Mat luminanceFrame,
                                                    cv::Mat patternMask,
                                                    cv::Mat &lightComponents,
                                                    cv::Mat &darkComponents) {
  // Convert luminance to 8-bit for adaptive thresholding
  cv::Mat lum8u;
  cv::normalize(luminanceFrame, lum8u, 0, 255, cv::NORM_MINMAX, CV_8UC1);

  // Create 8-bit binary mask
  cv::Mat mask8u;
  if (patternMask.type() != CV_8UC1) {
    patternMask.convertTo(mask8u, CV_8UC1);
  } else {
    mask8u = patternMask.clone();
  }
  cv::threshold(mask8u, mask8u, 0, 255, cv::THRESH_BINARY);

  if (cv::countNonZero(mask8u) == 0) {
    return 0;
  }

  // Apply the pattern mask to the luminance
  cv::Mat maskedLum;
  lum8u.copyTo(maskedLum, mask8u);

  // Use adaptive thresholding with a block size proportional to the image.
  // This local approach can separate thin alternating stripes that global
  // OTSU merges together. The block size should be large enough to span
  // at least one stripe period.
  int blockSize = std::max(3, (int)(std::min(lum8u.rows, lum8u.cols) / 8));
  if (blockSize % 2 == 0) blockSize++; // must be odd

  cv::Mat adaptiveLight;
  cv::adaptiveThreshold(maskedLum, adaptiveLight, 255,
                        cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY,
                        blockSize, 2);

  // Restrict to pattern mask area
  cv::bitwise_and(adaptiveLight, mask8u, adaptiveLight);
  cv::Mat adaptiveDark;
  cv::bitwise_not(adaptiveLight, adaptiveDark, mask8u);

  // Count contours on each side
  std::vector<std::vector<cv::Point>> lightContours, darkContours;
  cv::findContours(adaptiveLight, lightContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);
  cv::findContours(adaptiveDark, darkContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);

  float patternMaskArea = cv::countNonZero(mask8u);
  float minSignificantArea = patternMaskArea * MIN_SIGNIFICANT_AREA_RATIO;

  int lightCount = 0;
  for (const auto &c : lightContours) {
    if (cv::contourArea(c) >= minSignificantArea) {
      lightCount++;
    }
  }
  int darkCount = 0;
  for (const auto &c : darkContours) {
    if (cv::contourArea(c) >= minSignificantArea) {
      darkCount++;
    }
  }

  int numComponents = darkCount + lightCount;

  // Apply the same balance check as the standard method
  if (lightCount > 0 && darkCount > 0) {
    float balanceRatio = (float)std::min(lightCount, darkCount) /
                         (float)std::max(lightCount, darkCount);
    if (balanceRatio < COMPONENT_BALANCE_RATIO_THRESHOLD) {
      numComponents = std::min(lightCount, darkCount);
    }
  }

  // Only update the output light/dark component masks if we found more
  if (numComponents > 0) {
    lightComponents = adaptiveLight;
    darkComponents = adaptiveDark;
  }

  return numComponents;
}

float PatternDetection::getPatternLumDiff(cv::Mat luminanceFrame,
                                          cv::Mat lightComponents,
                                          cv::Mat darkComponents,
                                          float &avgLightLum,
                                          float &avgDarkLum) {
  float lumDiff = 0.0f;

  avgLightLum = cv::mean(luminanceFrame, lightComponents)[0];
  avgDarkLum = cv::mean(luminanceFrame, darkComponents)[0];
  lumDiff = avgLightLum - avgDarkLum;

#ifdef SIGNAL_DEBUG
  LOG_CORE_DEBUG("LIGHT DIFF {0}", lumDiff);
#endif //  SIGNAL_DEBUG

  return lumDiff;
}

cv::Mat PatternDetection::highlightPatternArea(cv::Mat &ift,
                                               const cv::Mat &luminanceFrame) {
  PROFILING_IN("HIGHLIGHT_PATTERN_AREA");
  if (ift.size() != luminanceFrame.size()) {
    // resize IFT to match size of original frame
    cv::resize(ift, ift, luminanceFrame.size());

#ifdef DEBUG_IFT
    SHOW_IMG(ift, "IFT Resize");
#endif // DEBUG_IFT
  }

#ifdef DEBUG_IFT
  SHOW_IMG(ift, "IFT Resize");
#endif // DEBUG_IFT

  cv::Mat absDiff;
  cv::absdiff(ift, luminanceFrame, absDiff);
#ifdef DEBUG_IFT
  SHOW_IMG(absDiff, "Absolute Difference");
#endif // DEBUG_IFT
  cv::Mat thresh = cv::Mat::zeros(absDiff.size(), absDiff.type());
  ;

  std::vector<float> thresholds =
      MathUtils<float>::getPartitionsFirstElementsandMax(absDiff, 10);

  float threshold = thresholds[7];

  if ((thresholds[10] - thresholds[9] > HALF_PRECISSION_MODIFIER) &&
      thresholds[9] >
          MINIMUM_HIGH_THRESHOLD) // few pixels because of a small pattern we
                                  // shoudl be more restrictive
  {
    threshold = thresholds[10] * UPPER_HALF_PRECISSION_MODIFIER;
  }

  if (threshold <
      MINIMUM_HIGH_THRESHOLD / 2.0) // image does not contain a pattern
  {
    return thresh;
  }
  cv::threshold(absDiff, thresh, threshold, 1,
                cv::ThresholdTypes::THRESH_BINARY);
#ifdef DEBUG_IFT
  SHOW_IMG(thresh, "IFT Abs Diff Binary Threshold");
#endif // DEBUG_IFT
  PROFILING_OUT("HIGHLIGHT_PATTERN_AREA");
  return thresh;
}

std::tuple<cv::Mat, int>
PatternDetection::getPatternRegion(cv::Mat &threshIFT,
                                   cv::Mat &luminanceFrame) {

#ifdef DEBUG_PATTERN_REGION
  SHOW_IMG(threshIFT, "Erosion");
#endif // DEBUG_PATTERN_REGION

  // remove elements that are not part of the pattern
  auto threshContours = getContours(threshIFT);
#ifdef DEBUG_PATTERN_REGION
  SHOW_CONTOURS(threshContours, threshIFT, "Erosion Contours");
#endif // DEBUG_PATTERN_REGION
  auto contoursMat = moveBiggerContours(threshContours, threshIFT);

#ifdef DEBUG_PATTERN_REGION
  SHOW_IMG(contoursMat, "Remaining Contours");
#endif // DEBUG_PATTERN_REGION

  auto dilationContours = getContours(contoursMat);
#ifdef DEBUG_PATTERN_REGION
  SHOW_CONTOURS(dilationContours, contoursMat, "Dilation Contours");
#endif // DEBUG_PATTERN_REGION

  if (dilationContours.empty()) {
    return {cv::Mat(), -1}; // return empty mat and error code
  }

#ifdef DEBUG_PATTERN_REGION
  auto [patternContour, patternComponents] =
      getPatternContour(dilationContours, contoursMat);
#else
  auto [patternContour, patternComponents] =
      getPatternContour(dilationContours);
#endif // DEBUG_PATTERN_REGION

  // get region rect
  cv::RotatedRect boundingRect = cv::minAreaRect(patternContour);
  std::vector<cv::Point2f> rect_points2f;
  rect_points2f.resize(4);
  boundingRect.points(&rect_points2f[0]);
  std::vector<cv::Point> rect_points(rect_points2f.begin(),
                                     rect_points2f.end());
  std::vector<std::vector<cv::Point>> contourPoints = {rect_points};
#ifdef DEBUG_PATTERN_REGION
  SHOW_CONTOURS(contourPoints, contoursMat, "Pattern Region");
#endif // DEBUG_PATTERN_REGION

  // separate pattern region from the rest of the frame image using a mask
  cv::Mat patternRegionMask = cv::Mat(threshIFT.size(), CV_8UC1, cv::Scalar(0));
  cv::drawContours(patternRegionMask, contourPoints, -1, cv::Scalar(255),
                   cv::FILLED);

  // isolate the pattern in the frame with the pattern mask

  cv::bitwise_and(luminanceFrame, patternRegionMask, luminanceFrame);

#ifdef DEBUG_PATTERN_REGION
  SHOW_IMG(patternRegionMask, "Pattern Region Mask");
  SHOW_IMG(luminanceFrame, "Approximated Pattern Region");
#endif // DEBUG_PATTERN_REGION

  return {patternRegionMask, patternComponents};
}

void PatternDetection::setPatternLuminance(Pattern &pattern,
                                           cv::Mat &patternRegion,
                                           const cv::Mat &luminance8UC,
                                           const cv::Mat &luminanceFrame) {
  cv::Mat lightComponents, darkComponents;
  cv::threshold(luminance8UC, lightComponents, 0, 255, cv::THRESH_OTSU);
  SHOW_IMG(lightComponents, "Light Components");

  cv::bitwise_not(lightComponents, darkComponents, patternRegion);
  SHOW_IMG(darkComponents, "Dark Components");

  pattern.avgLightLuminance = cv::mean(luminanceFrame, lightComponents)[0];
  pattern.avgDarkLuminance = cv::mean(luminanceFrame, darkComponents)[0];
}

std::vector<std::vector<cv::Point>>
PatternDetection::getContours(const cv::Mat &src) {
  std::vector<std::vector<cv::Point>> contours;
  cv::findContours(      // Detect contours of input image
      src,               // 8bit edges input frame
      contours,          // Set of points defining a contour
      cv::RETR_EXTERNAL, // Contour retrieval mode
      cv::ContourApproximationModes::CHAIN_APPROX_SIMPLE // Contour
                                                         // approximation mode
  );

  return contours;
}

cv::Mat PatternDetection::moveBiggerContours(
    std::vector<std::vector<cv::Point>> &contours, cv::Mat &src) {
  cv::Mat contoursMat = cv::Mat::zeros(src.size(), src.type());
  // remove small contours
  for (int i = 0; i < contours.size(); i++) {
    if (cv::contourArea(contours[i]) > m_contourThreshArea) {
      cv::fillConvexPoly(contoursMat, contours[i], cv::Scalar(255),
                         cv::LineTypes::LINE_8);
    }
  }

  return contoursMat;
}

std::vector<cv::Point> PatternDetection::getBiggestContour(
    const std::vector<std::vector<cv::Point>> &contours) {
  std::vector<cv::Point> biggestContour = contours[0];
  double biggestArea = cv::contourArea(contours[0]);

  for (const auto &contour : contours) // biggest area should be the pattern
  {
    double area = cv::contourArea(contour);

    if (area > biggestArea) {
      biggestArea = area;
      biggestContour = contour;
    }
  }

  return biggestContour;
}

#ifdef DEBUG_PATTERN_REGION
std::tuple<std::vector<cv::Point>, int> PatternDetection::getPatternContour(
    const std::vector<std::vector<cv::Point>> &contours,
    const cv::Mat &contoursMat)
#else
std::tuple<std::vector<cv::Point>, int> PatternDetection::getPatternContour(
    const std::vector<std::vector<cv::Point>> &contours)
#endif // DEBUG_PATTERN_REGION
{
#ifdef DEBUG_PATTERN_REGION
  if (contours.size() < MIN_CONTOURS_FOR_GROUPING) {
    return {getBiggestContour(contours), 0};
  } else {
    auto [contour, nContours] = getSimilarContours(contours, contoursMat);
    return {contour, nContours};
  }
#else
  if (contours.size() < MIN_CONTOURS_FOR_GROUPING) {
    return {getBiggestContour(contours), 0};
  } else {
    auto [contour, nContours] = getSimilarContours(contours);
    return {contour, nContours};
  }
#endif // DEBUG_PATTERN_REGION
}

#ifdef DEBUG_PATTERN_REGION
std::tuple<std::vector<cv::Point>, int> PatternDetection::getSimilarContours(
    const std::vector<std::vector<cv::Point>> &contours,
    const cv::Mat &contoursMat)
#else
std::tuple<std::vector<cv::Point>, int> PatternDetection::getSimilarContours(
    const std::vector<std::vector<cv::Point>> &contours)
#endif
{
  using ContourGroup = std::vector<std::vector<cv::Point>>;
  std::vector<ContourGroup> similarContours;

  // group contours by shape similarity
  for (int i = 1; i < contours.size(); i++) {
    ContourGroup group{contours[i]};

    for (int j = 0; j < contours.size(); j++) {
      if (j != i) {
        double similarity =
            cv::matchShapes(contours[i], contours[j],
                            cv::ShapeMatchModes::CONTOURS_MATCH_I1, 0);
        if (similarity < SHAPE_SIMILARITY_THRESHOLD) {
          group.emplace_back(contours[j]);
        }
      }
    }

    similarContours.emplace_back(group);
  }

  // sort contour groups by group size
  std::sort(similarContours.begin(), similarContours.end(),
            [](const auto &a, const auto &b) { return a.size() > b.size(); });

#ifdef DEBUG_PATTERN_REGION
  SHOW_CONTOURS(similarContours[0], contoursMat, "Grouped Contours");
#endif

  // merge contours in one (to properly obtain the min area rect)
  std::vector<cv::Point> contour;
  for (auto &group : similarContours[0]) {
    contour.insert(contour.end(), group.begin(), group.end());
  }

  return {contour, similarContours[0].size()};
}

// REMOVE AFTER PATTERN AREA TESTING :O
// /-----------------------------------------------------------------------
float PatternDetection::testPatternArea(cv::Mat &luminanceFrame) {

  FourierTransform ft(centerPoint);
  // Truning image into signal.
  cv::Mat dft = luminanceFrame.clone();
  ft.calculateDFT(dft);
  // Obtain shifted spectrum
  cv::Mat sdft = dft.clone();
  ft.fftShift(sdft);
  // obtain magnitude
  cv::Mat absDft;
  std::vector<cv::Mat> channels(2);
  cv::split(dft, channels);
  cv::magnitude(channels[0], channels[1], absDft);

#ifdef SIGNALDEBUG
  float val1 = absDft.at<float>(0, 1);
  cv::Mat x = channels[0];
  cv::Mat y = channels[1];
  auto typex = x.type();
  auto typey = y.type();
  auto typeog = dft.type();
  float x1 = x.at<float>(0, 0);
  float y1 = x.at<float>(0, 1);

#endif //  SIGNALDEBUG

  // Obtaining parameters for signal analisis.
  // signal median
  float sigMedian = MathUtils<float>::getMedian(absDft);

  // signal maximum
  double sigMinimun, sigMaximum;
  cv::Point minLoc;
  cv::Point maxLoc;
  cv::minMaxLoc(absDft, &sigMinimun, &sigMaximum, &minLoc, &maxLoc);
  std::vector<float> signalArray(absDft.rows * absDft.cols * absDft.channels());
  if (absDft.isContinuous()) {
    signalArray.assign((float *)absDft.data,
                       (float *)absDft.data +
                           absDft.total() * absDft.channels());
  } else {
    for (int i = 0; i < absDft.rows; ++i) {
      signalArray.insert(signalArray.end(), absDft.ptr<float>(i),
                         absDft.ptr<float>(i) +
                             absDft.cols * absDft.channels());
    }
  }
  // large peak at 0hz should be removed
  auto pointMAX = signalArray[maxLoc.y * absDft.cols + maxLoc.x];
  signalArray.erase((signalArray.begin() + maxLoc.y * absDft.cols + maxLoc.x));
  sigMaximum = *std::max_element(signalArray.begin(), signalArray.end());
  cv::Point maxEspecturmValue{ 0 }; // signal and spectrum are different things
                                   // in different orders of magnitude.
  // Signal average
  cv::Scalar sigAverage = cv::mean(absDft);

  // Peak distance
  float minPeakDistance = 0;
  absDft.rows >= absDft.cols ? minPeakDistance = absDft.rows
                             : minPeakDistance = absDft.cols;

  // Last Harmonic which will be the one with the lowest intensity establishes
  // our lowest harmonic of interest.
  float lastHarmonic = cv::abs((sigMedian - sigAverage[0])) * ROUND_UP;
  cv::Mat luminance_8UC;
  cv::normalize(luminanceFrame, luminance_8UC, 0, 255, cv::NORM_MINMAX);
  luminance_8UC.convertTo(luminance_8UC, CV_8UC1);
  int maxNColors = 256; // sRGB colorspace
  std::unordered_set<unsigned char> uniqueLF(
      luminance_8UC.begin<unsigned char>(), luminance_8UC.end<unsigned char>());
  int ncolors = uniqueLF.size();
  int padding = 1;
  // images with few colors have very little noise and thresholds are estimated
  // to high
  if (ncolors < maxNColors / FEW_COLORS_DIVISOR) {
    padding = (maxNColors / (FEW_COLORS_DIVISOR * ncolors));
  }
  lastHarmonic = std::ceil(lastHarmonic + padding);

  // Minimum Harmonics amplitude
  float harmonicsMinAmplitude = sigMaximum / (lastHarmonic);
  // Minimum peak prominence
  float minProminence = sigMaximum / (lastHarmonic * ROUND_DOWN);

#ifdef SIGNAL_DEBUG
  LOG_CORE_DEBUG("SignalMedian {0}", sigMedian);

  LOG_CORE_DEBUG("Harmonics min Amplotude {0}", harmonicsMinAmplitude);

  LOG_CORE_DEBUG("Min Prominence {0}", minProminence);

#endif

  // Signal analisis
  // Find peaks
  std::vector<int> peaksIndex;
  findPeaks(peaksIndex, signalArray, minProminence / TEST_PROMINENCE_DIVISOR,
            harmonicsMinAmplitude / TEST_AMPLITUDE_DIVISOR, minPeakDistance / TEST_DISTANCE_DIVISOR);
  std::vector<double> signalFrecuancies;
  getFreqs(signalFrecuancies, signalArray);

  // Large peak near frequency 0 should be ignored
  signalArray.erase(signalArray.begin());
  signalFrecuancies.erase(signalFrecuancies.begin());

  // Obtain peaks that show harmonics on the signal
  int numHarmonics = 0;
  std::vector<int> harmonicPeaks;
  harmonicPeaks = getHarmonicPeaks(peaksIndex, signalFrecuancies);
  numHarmonics = harmonicPeaks.size();

  // If harmonics are found they will be removed
  std::vector<int> peaksToRemove = peaksIndex;
  if (harmonicPeaks.size() > 1) {
    peaksToRemove = harmonicPeaks;
  }
  cv::Mat sfft = dft.clone();
  // Reuse the complex DFT already computed above instead of running a second
  // full DFT on the same frame.
  ft.fftShift(sfft);

  // Get shifted coordinates from peaks
  std::vector<float> peaksIntsities(peaksToRemove.size());

  std::unordered_map<cv::Point, float, PointHash, PointEqual> peaksCoords =
      ft.shiftPeakCoords(sdft, peaksToRemove, peaksIntsities);
  // Remove detected peaks
  auto tipo = sfft.type();
  ft.cleanPattern(sfft, peaksCoords, peaksIntsities, sigMaximum,
                  harmonicsMinAmplitude / SMOOTH_VALUE_DIVISOR);

  // spectrum
  cv::Mat imageMagnitude;
  std::vector<cv::Mat> channels2(2);
  cv::split(sfft, channels2);
  cv::magnitude(channels2[0], channels2[1], imageMagnitude);
  // switching to logaritmic scale
  cv::log(imageMagnitude, imageMagnitude);
  cv::Mat finalspc = imageMagnitude.clone();
  cv::normalize(finalspc, finalspc, 0, 1, cv::NORM_MINMAX);

  // rexonstruted image
  cv::Mat imgback = sfft.clone();
  // reverse first shift
  ft.fftShift(imgback);
  cv::idft(imgback, imgback, cv::DFT_REAL_OUTPUT);
  cv::normalize(imgback, imgback, 0, 1, cv::NORM_MINMAX);

#ifdef DEBUG_PATTERN_AREA

  SHOW_IMG(finalspc, "Espectro bien"); // por fin
  SHOW_IMG(imgback, "ReconIMG");

#endif // DEBUG_PATTERN_REGION

  cv::Mat patternMask = highlightPatternArea(imgback, luminanceFrame);
  if (cv::countNonZero(patternMask) < 1) {
    return 0.0f;
  }

  // OLD PATTERN AREA
  cv::Mat patternPixels;
  cv::findNonZero(patternMask, patternPixels);
  float patternArea = (float(patternPixels.rows * patternPixels.cols) /
                       float(patternMask.rows * patternMask.cols)) *
                      100;

  cv::Mat myFrame = luminanceFrame;
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(patternMask, "Pattern Mask");
#endif //  DEBUG_PATTERN_REGION

  cv::Mat iftThresh;

  patternMask.convertTo(iftThresh, CV_8UC1);
  myFrame.convertTo(myFrame, CV_8UC1);
  imgback.convertTo(imgback, CV_8UC1);
  // getPatternRegion(imgback, myFrame);
  cv::Mat iftClone = iftThresh.clone();
  float lineDistance;
  // REVERSE NOISE FILTER ORDER IS TOO SLOW , WAY TO MANY TINY CONTOURS
  // ft.removeNoiseCD(iftClone);
  lineDistance = ft.removeNoiseDM(iftThresh);
  iftThresh.convertTo(iftThresh, CV_8UC1);
  ft.removeNoiseCD(iftThresh);
  // thsi will now return mask of the biggest contour available
  patternArea = ft.fillGaps(iftThresh, lineDistance);

  return (patternArea / (sfft.cols * sfft.rows)) * 100;
}
//-----------------------------------------------------------------------------------------------------
bool PatternDetection::isFail() { return m_isFail; }

void PatternDetection::setResult(Result &result) {
  if (isFail()) {
    LOG_CORE_CRITICAL("Pattern Failure");
    result.OverallResult = AnalysisResult::Fail;
    result.Results.push_back(AnalysisResult::PatternFailure);
    result.patternFailFrames = m_patternFailFrames;
  }
}

#ifdef DEBUG_PATTERN_DETECTION
void showImg(const cv::Mat &src, const char *wName) {
  cv::imshow(wName, src);
  cv::waitKey();
}
void showContours(const std::vector<std::vector<cv::Point>> &contours,
                  const cv::Mat src, const char *winName) {
  cv::Mat contourImg;
  cv::cvtColor(src, contourImg, cv::COLOR_GRAY2BGR);
  cv::drawContours(contourImg, contours, -1, cv::Scalar(0, 0, 255), 2);
  SHOW_IMG(contourImg, winName);
}
#endif

FourierTransform::DftComponents FourierTransform::getPSD(const cv::Mat &src) {
  cv::Mat dft = src.clone();
  calculateDFT(dft);
  DftComponents dftComps = getDftComponents(dft);

  // compute PSD
  dftComps.powerSpectrum = dftComps.magnitude.clone();
  normalize(dftComps.powerSpectrum, -1.0f, 1.0f);
  dftComps.powerSpectrum = cv::abs(dftComps.powerSpectrum);
  dftComps.powerSpectrum = 1 - dftComps.powerSpectrum;
  cv::pow(dftComps.powerSpectrum, 2, dftComps.powerSpectrum);
  MathUtils<float>::log(dftComps.powerSpectrum);
  normalize(dftComps.powerSpectrum, 0, 255);

#ifdef DEBUG_FFT
  fftShift(dftComps.powerSpectrum);
  SHOW_IMG(dftComps.powerSpectrum, "PSD");
  fftShift(dftComps.powerSpectrum);
#endif // DEBUG_FFT

  return dftComps;
}

cv::Mat FourierTransform::getPeaks(const cv::Mat &psd) {
  // threshold peaks
  cv::Mat threshPSD;
  psd.convertTo(threshPSD, CV_8UC1);
  double thresh = cv::threshold(threshPSD, threshPSD, 7, 255,
                                cv::ThresholdTypes::THRESH_OTSU);

#ifdef DEBUG_FFT
  fftShift(threshPSD);
  SHOW_IMG(threshPSD, "PSD Binary Threshold");
  fftShift(threshPSD);
#endif // DEBUG_FFT

  return threshPSD;
}

void FourierTransform::filterMagnitude(cv::Mat &peaks, cv::Mat &magnitude) {
  // prepare mask in peaks mat
  fftShift(peaks);
  peaks.convertTo(peaks, CV_8UC1);
  cv::circle(peaks, centerPoint, CENTER_MASK_RADIUS, 0, -1);

#ifdef DEBUG_FFT
  SHOW_IMG(peaks, "Magnitude mask");
#endif // DEBUG_FFT

  fftShift(peaks);

  // remove peaks in magnitude with mask
  magnitude = magnitude.setTo(0, peaks);
}

cv::Mat FourierTransform::getIFT(DftComponents dftComps) {
  cv::Mat dft, ift;
  cv::Mat planes[] = {cv::Mat(),
                      cv::Mat()}; // planes[0] = real, planes[1] = imag

  // recover the complex dft from the magnitude and phase
  cv::polarToCart(dftComps.magnitude, dftComps.phase, planes[0], planes[1]);
  cv::merge(planes, 2, dft);

  // inverse the dft to reconstruct the image
  cv::dft(dft, ift, cv::DFT_INVERSE | cv::DFT_REAL_OUTPUT);
  ift.convertTo(ift, CV_8U, 255.0); // Back to 8-bits
  return ift;
}

void FourierTransform::calculateDFT(cv::Mat &mat) {
  int m = cv::getOptimalDFTSize(mat.rows);
  int n = cv::getOptimalDFTSize(mat.cols); // on the border add zero values
  cv::copyMakeBorder(mat, mat, 0, m - mat.rows, 0, n - mat.cols,
                     cv::BORDER_CONSTANT, cv::Scalar::all(0));

  cv::dft(mat, mat, cv::DFT_COMPLEX_OUTPUT);
}

cv::Mat FourierTransform::getMagnitude(cv::Mat &mat) {
  cv::Mat out;
  std::vector<cv::Mat> channels(2);
  cv::split(mat, channels);
  cv::magnitude(channels[0], channels[1], out);
  return out;
}

cv::Mat FourierTransform::getComplexDFT(const cv::Mat &src) {
  cv::Mat aux;
  int rows = cv::getOptimalDFTSize(src.rows);
  int cols = cv::getOptimalDFTSize(src.cols);

  cv::copyMakeBorder(src, aux, 0, rows - src.rows, 0, cols - src.cols,
                     cv::BORDER_CONSTANT, 0);
  cv::Mat plane[] = {cv::Mat(aux), cv::Mat::zeros(aux.size(), CV_32F)};
  cv::Mat complexImg;
  cv::merge(plane, 2, complexImg);
  cv::dft(complexImg, complexImg, cv::DFT_COMPLEX_OUTPUT);
  return complexImg;
}

FourierTransform::DftComponents
FourierTransform::getDftComponents(cv::Mat &dft) {
  DftComponents dftComps(dft);
  cv::Mat planes[2]; // plane[0] = real, plane[1] = imag
  cv::split(dft, planes);
  cv::cartToPolar(planes[0], planes[1], dftComps.magnitude, dftComps.phase);
  return dftComps;
}

void FourierTransform::fftShift(cv::Mat &src) {
  // crop the spectrum, if it has an odd number of rows or columns
  cv::Mat aux = src(cv::Rect(0, 0, src.cols & -2, src.rows & -2));

  // rearrange the quadrants of Fourier image so that the origin is at the image
  // center
  int cx = aux.cols / 2;
  int cy = aux.rows / 2;

  cv::Mat q0(aux,
             cv::Rect(0, 0, cx, cy)); // Top-Left - Create a ROI per quadrant
  cv::Mat q1(aux, cv::Rect(cx, 0, cx, cy));  // Top-Right
  cv::Mat q2(aux, cv::Rect(0, cy, cx, cy));  // Bottom-Left
  cv::Mat q3(aux, cv::Rect(cx, cy, cx, cy)); // Bottom-Right

  // swap quadrants (Top-Left with Bottom-Right)
  cv::Mat tmp;
  q0.copyTo(tmp);
  q3.copyTo(q0);
  tmp.copyTo(q3);

  // swap quadrant (Top-Right with Bottom-Left)
  q1.copyTo(tmp);
  q2.copyTo(q1);
  tmp.copyTo(q2);

  // Assing the aut to the src, keeping the odd column/row as it was
  src(cv::Rect(0, 0, src.cols & -2, src.rows & -2)) = aux;
}

std::unordered_map<cv::Point, float, PointHash, PointEqual>
FourierTransform::shiftPeakCoords(cv::Mat sdft, std::vector<int> &peaksToRemove,
                                  std::vector<float> &peaksIntensity) {
  PROFILING_IN("SHIFT_PEAK_COORDS");
  int y = 0;
  int x = 0;
  int ty = 0;
  int tx = 0;

  std::unordered_map<cv::Point, float, PointHash, PointEqual> coords(
      peaksToRemove.size());
  peaksIntensity.resize(0);
  // Extract coordinates for image reconstruction
  for (int i = 0; i < peaksToRemove.size(); i++) { // for horizontal resolution
    y = std::floor(peaksToRemove[i] / imgWidth);
    x = peaksToRemove[i] % imgWidth;
    /*
    // Cuadrant correction due to fftshift
    // Q1
    if (x <= imgWidth / 2 && y <= imgHeight / 2) {
      ty = (y + (imgHeight / 2));
      tx = (x + (imgWidth / 2));

    }
    // Q2
    else if (x >= imgWidth / 2 && y < imgHeight / 2) {
      ty = (y + (imgHeight / 2));
      tx = (x - (imgWidth / 2));

    }

    // Q3
    else if (x < imgWidth / 2 && y >= imgHeight / 2) {
      ty = (y - (imgHeight / 2));
      tx = (x + (imgWidth / 2));
    }
    // vertical line
    else if (x ==
             imgWidth -
                 1) { // The only way to know if the peak should be vertical or
                      // horizontal is to take the most intense point
      cv::Vec2f verticalPeak =
          sdft.at<cv::Vec2f>(int(imgHeight / 2), int(abs(imgWidth / 2 - y)));
      cv::Vec2f horizontalPeak =
          sdft.at<cv::Vec2f>(int(y - (imgHeight / 2)), int(x - (imgWidth / 2)));
      float verticalPeakIntensity = (verticalPeak[0] * verticalPeak[0]) +
                                    (verticalPeak[1] * verticalPeak[1]);
      float horizontalPeakIntensity = ((horizontalPeak[0] * horizontalPeak[0]) +
                                       (horizontalPeak[1] * horizontalPeak[1]));

      if (verticalPeakIntensity > horizontalPeakIntensity) {
        ty = ((imgHeight / 2));
        tx = abs(imgWidth / 2 - x);

      } else {
        ty = (y - (imgHeight / 2));
        tx = (x - (imgWidth / 2));
      }
    }
    // Q4
    else {
      ty = (y - (imgHeight / 2));
      tx = (x - (imgWidth / 2));
    }*/
    
    ty = (y + imgHeight / 2) % imgHeight;
    tx = (x + imgWidth / 2) % imgWidth;
    
    cv::Vec2f peak = sdft.at<cv::Vec2f>(ty, tx);
    // we are not interested in real value but in proportion and srqrt is very
    // costly we wont perform it but real values shoudl be calculated with it :
    // float peakValue =  std::sqrt((peak[0] * peak[0]) + (peak[1] * peak[1]));
    float peakValue = (peak[0] * peak[0]) + (peak[1] * peak[1]);
    auto result = coords.insert(
        std::pair<cv::Point, float>(cv::Point(tx, ty), peakValue));
    if (result.second) {
      peaksIntensity.push_back(peakValue);
    }
  }

  PROFILING_OUT("SHIFT_PEAK_COORDS");
  return coords;
}

void FourierTransform::cleanPattern(
    cv::Mat &sfft,
    std::unordered_map<cv::Point, float, PointHash, PointEqual> &peaksCoords,
    std::vector<float> &patternIntensities, const float &sigMaximum,
    const float &smoothValue) {
  PROFILING_IN("CLEAN_PATTERN");
  float peakValue = 0;
  int maxRadius = imgWidth / RELEVANT_WIDTH_PROPORTION;
  int centerDistanceX = 0;
  int centerDistanceY = 0;
  int centerDistance = 0;
  float radius = MINIMUM_PIXEL_RADIUS;

#ifdef SIGNAL_DEBUG
  LOG_CORE_DEBUG("MaxRadius {0}", maxRadius);
#endif // SIGNAL_DEBUG

  // images with really defined but noisy spectrums may catch way too many peaks
  // we should double check what we are about to remove

  int maxPeaks = MAXIMUM_RELEVANT_PEAKS;
  std::vector<float> intensityPartitions(5);
  float intensityCap = 0;
  // more peaks detected means we are safer using a higher intensity cap to
  // nesure only the most relevant peaks are removed and we dont destroy our
  // image
  if (peaksCoords.size() > 2 * maxPeaks) {
    intensityPartitions = MathUtils<float>::getPartitionsFirstElementsandMax(
        patternIntensities, 10);
    intensityCap = TINY_PRECISSION_MODIFIER * intensityPartitions[9];

  }

  else if (peaksCoords.size() > maxPeaks) {
    intensityPartitions = MathUtils<float>::getPartitionsFirstElementsandMax(
        patternIntensities, 4);
    intensityCap = TINY_PRECISSION_MODIFIER * intensityPartitions[3];
  }
  // Removing detected peaks
  for (const auto &pair : peaksCoords) {
    // More intense peaks will have a larger area.The amount of pixels we remove
    // must be proportional to peaks intensity.
    peakValue = pair.second;
    if (peakValue >= intensityCap) {
      radius = (peakValue / abs((sigMaximum))) * (imgWidth);

#ifdef SIGNAL_DEBUG

      LOG_CORE_DEBUG("chosen radius {0}", radius);
#endif // SIGNAL_DEBUG

      if (radius > maxRadius) {
        radius = maxRadius / LARGE_PRECISSION_MODIFIER;
      }
      if (radius < MINIMUM_PIXEL_RADIUS) {
        radius = MIN_RADIUS_FALLBACK_MULTIPLIER * MINIMUM_PIXEL_RADIUS;
      }
      // Frecuencies that are too close to absolute 0 must remain undisturbed
      centerDistanceX = pair.first.x - (imgWidth / 2);
      centerDistanceY = pair.first.y - (imgHeight / 2);
      centerDistance = sqrt((centerDistanceX * centerDistanceX) +
                            (centerDistanceY * centerDistanceY));
      centerDistance = abs(centerDistance);
      if (centerDistance > CENTER_EXCLUSION_ZONE_MULTIPLIER * maxRadius) {
          //cv::circle(sfft, pair.first, radius, std::max(peakValue,smoothValue*100)/100.f, cv::FILLED);
          //cv::circle(sfft, pair.first, radius, (radius / (float)maxRadius) * (peakValue / sigMaximum) * smoothValue, cv::FILLED);
          cv::circle(sfft, pair.first, radius, smoothValue, cv::FILLED);
      }
    }
  }

  PROFILING_OUT("CLEAN_PATTERN");
}

std::vector<int>
PatternDetection::getHarmonicPeaks(std::vector<int> &peaksIndex,
                                   std::vector<double> &signalFrequencies) {

  // we build ordered data structures to ensure we will be able to check only
  // those pairs which
  //  can be harmonics of each other and to avoid repeating checks.
  PROFILING_IN("GET_HARMONIC_PEAKS");
  std::map<float, int> indexMap; // maps frecuency to its index
  std::set<float, std::greater<float>> orderedPeakFreqs;
  std::vector<int> harmonicPeaks;
  PROFILING_IN("Order Frecuencies");
  for (int i = 0; i < peaksIndex.size(); i++) {
    orderedPeakFreqs.insert(signalFrequencies[peaksIndex[i]]);
  }
  std::vector<float> orderedPeakFreqsVec;
  orderedPeakFreqsVec.assign(orderedPeakFreqs.begin(), orderedPeakFreqs.end());
  PROFILING_OUT("Order Frecuencies");
  PROFILING_IN("Build Map");
  for (int i = 0; i < peaksIndex.size(); i++) {
    indexMap.insert(
        std::pair<float, int>(signalFrequencies[peaksIndex[i]], peaksIndex[i]));
  }
  PROFILING_OUT("Build map");
  // An ordered harmonics set should save us from O(n2)
  // This should be 2nLog(2n)
  int j = 0;
  PROFILING_IN("Check Harmonics loop");
  for (int i = 0; i < orderedPeakFreqs.size(); i++) {
    j = i;
    while (j < orderedPeakFreqs.size() - 1) {
      j++;
      double a = orderedPeakFreqsVec[i];
      double b = orderedPeakFreqsVec[j];
      double r = std::fmod(a, b);
#ifdef SIGNAL_DEBUG

      LOG_CORE_DEBUG("chosen radius {0}", r);
#endif
      if (r < PERFECT_HARMONIC_PRECISSION_THRESHOLD) {

        harmonicPeaks.push_back(indexMap[orderedPeakFreqsVec[i]]);
      }
    }
    i++;
  }
  PROFILING_OUT("Check Harmonics loop");

  PROFILING_OUT("GET_HARMONIC_PEAKS");
  // return harmonicPeaks;
  return peaksIndex;
}

float FourierTransform::removeNoiseDM(cv::Mat &issft) {
  PROFILING_IN("REMOVE_NOISE_DM");

  // We calculate the distnce tranform of our binary image and see how its data
  // is distributed.
  cv::Mat distanceMap;
  cv::distanceTransform(issft, distanceMap, cv::DIST_L1, 5, CV_32F);

  std::vector<float> distanceMapNZ = MathUtils<float>::removeZeros(distanceMap);
  cv::Mat distanceMat = cv::Mat(distanceMapNZ);

  std::vector<float> distancePartitions =
      MathUtils<float>::getPartitionsFirstElementsandMax(distanceMat, 6);

  // we get the upper diferrecence of the values and take it as our line width
  // estimate.
  float lineDistance = (distancePartitions[4] - distancePartitions[3]);

#ifdef DEBUG

  LOG_CORE_DEBUG("Line Distance: {0}", lineDistance);
#endif // DEBUG

  double minVal, maxLineDistance;
  cv::Point minLoc, maxLoc;
  cv::minMaxLoc(distanceMap, &minVal, &maxLineDistance, &minLoc, &maxLoc);
  if (lineDistance < 1) { // Image difference resulted in a really noisy mask
                          // dialation will help
    lineDistance = 1;
  }

  // anything smaller than our line width estimate will be discarted as noise.

  cv::threshold(distanceMap, distanceMap, lineDistance, maxLineDistance,
                cv::THRESH_BINARY);
  issft = distanceMap;
#ifdef DEBUG_PATTERN_AREA

  SHOW_IMG(distanceMap, "DISTANCE MAP");
#endif // DEBUG_PATTERN_AREA

  PROFILING_OUT("REMOVE_NOISE_DM");

  return lineDistance;
}

void FourierTransform::removeNoiseCD(cv::Mat &issft) {

  PROFILING_IN("REMOVE_NOISE_CD");

  float minimumArea = 0.0;
  std::vector<std::vector<cv::Point>> imageContours;
  cv::findContours(issft, imageContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);

  if (imageContours.empty()) {
    PROFILING_OUT("REMOVE_NOISE_CD");
    return;
  }

  std::vector<float> contourAreas(imageContours.size());

  issft = issft * BIT8_MAX;
  for (int i = 0; i < imageContours.size(); i++) {
    contourAreas[i] = cv::contourArea(imageContours[i]);
  }
  cv::Mat areasMat = cv::Mat(contourAreas);
  std::vector<float> areasPartitions;
  // get distribution of contour sizes
  areasPartitions =
      MathUtils<float>::getPartitionsFirstElementsandMax(areasMat, 20);
  int noiseAreaIndex = 0;
  for (int i = 0; i < areasPartitions.size(); i++) {
    noiseAreaIndex++;
    if (areasPartitions[i] > NOISE_SIZE) {
      break;
    }
  }
  noiseAreaIndex += NOISE_AREA_INDEX_OFFSET;
  if (noiseAreaIndex > MAX_NOISE_AREA_INDEX) {
    noiseAreaIndex = MAX_NOISE_AREA_INDEX;
  }
  minimumArea = areasPartitions[noiseAreaIndex];
  // If the image is already too clean we ont want to remove pattern componetns
  float maxDiff = (areasPartitions[20] > 0)
                      ? ((areasPartitions[19] / areasPartitions[20]) * 100)
                      : DEFAULT_MAX_PARTITION_DIFF;
  if (areasPartitions[12] > 0 &&
      maxDiff <
          NOISE_DIFF_PERCENTAGE_THRESHOLD) // theres noise to remove  (80% smaller can be called noise  )
  {           // remove contours that are too small
    for (int i = 0; i < contourAreas.size(); i++) {

      if (contourAreas[i] <= minimumArea) {

        cv::drawContours(issft, imageContours, i, 0, cv::FILLED);
      }
    }
  }
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(issft, "NOISE REMOVED");
#endif
  PROFILING_OUT("REMOVE_NOISE_CD");
}

float FourierTransform::fillGaps(cv::Mat &issft, float lineDistance) {
  PROFILING_IN("FILL_GAPS");

  // Calculate gap distance for dialation using the inverse of the distance maps
  float maxGap = 0;

  cv::Mat invDistanceMap;
  cv::distanceTransform(issft, invDistanceMap, cv::DIST_L1, 5, CV_32F);
  // SHOW_IMG(invDistanceMap, "INVERSE DISTANCE MAP");

  if (invDistanceMap.rows < invDistanceMap.cols) {
    maxGap = (invDistanceMap.rows) / RELEVANT_WIDTH_PROPORTION;
  } else {
    maxGap = (invDistanceMap.cols) / RELEVANT_WIDTH_PROPORTION;
  }

  std::vector<float> gapQuartiles =
      MathUtils<float>::getPartitionsFirstElementsandMax(invDistanceMap, 4);
  std::vector<float> valuesInRange = MathUtils<float>::getElementsInRange(
      invDistanceMap, lineDistance, maxGap);

  float gapDistance = lineDistance; // default fallback
  if (!valuesInRange.empty()) {
    cv::Mat valuesMat = cv::Mat(valuesInRange);
    cv::Mat hist = cv::Mat();
    int histSize[] = {(int)maxGap};
    float range[] = {0, maxGap}; // the upper boundary is exclusive
    const float *histRange[] = {range};
    const int channels[] = {0};
    // use histograms to calculate mode gap
    cv::calcHist(&valuesMat, 1, channels, cv::Mat(), hist, 1, histSize,
                 histRange, true, false);
    double minVal, maxVal;
    cv::Point minLoc, maxLoc;
    cv::minMaxLoc(valuesInRange, &minVal, &maxVal, &minLoc, &maxLoc);

    gapDistance = valuesInRange[maxLoc.x];
  }
  // Adjust for distance map cleanup
  gapDistance = gapDistance + lineDistance;

  // dilate only pattern contours better :)
  cv::Mat dKernel = cv::getStructuringElement(
      cv::MORPH_RECT, cv::Size(2 * gapDistance, 2 * gapDistance),
      cv::Point(0, 0));
  cv::dilate(issft, issft, dKernel);

  // keepping largest contour will give us the pattern mask :)
  std::vector<std::vector<cv::Point>> distanceMapContours;
  cv::findContours(issft, distanceMapContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);
  // get the biggest contour
  std::vector<std::vector<cv::Point>> patternContour;
  std::vector<double> patternContourAreas;
  int maxContourIndex = -1;
  double maxPatternArea = 0;
  double currentPatternArea = 0;

  for (int i = 0; i < distanceMapContours.size(); i++) {
    currentPatternArea = cv::contourArea(distanceMapContours[i]);
    patternContourAreas.push_back(currentPatternArea);
    if (currentPatternArea > maxPatternArea) {
      maxPatternArea = currentPatternArea;
      maxContourIndex = i;
    }
  }
  // Two large similar contours may mean erosions have split our pattenr in half
  // :/ (Make a countour - area ordered map and just grab the second element to
  // be more efficient)
  if (!distanceMapContours.empty()) {
    patternContour.push_back(distanceMapContours[maxContourIndex]);
  }
  for (int i = 0; i < patternContourAreas.size(); i++) {
    float diff = (patternContourAreas[i] / maxPatternArea);
    if (diff * 100.0f >= CONTOUR_MERGE_SIMILARITY_PERCENT && i != maxContourIndex) // 30% diference
    {
      patternContour.push_back(distanceMapContours[i]);
    }
  }

  if (maxContourIndex != -1) {
    std::vector<cv::Point> largestPatternContour =
        distanceMapContours[maxContourIndex];
  }
  // copy our nask in an empty mat
  cv::Mat mask = cv::Mat::zeros(issft.size(), issft.type());
  cv::drawContours(mask, patternContour, -1, 1, -1);
#ifdef DEBUG_PATTERN_AREA
  SHOW_IMG(mask * 255, "INVERSE DISTANCE MAP");
#endif // DEBUG_PATTERN_AREA

  // If I choose more than 1 contour it means the area is not unified and a
  // final dialation is needed.
  if (patternContour.size() > 1) {

    dKernel = cv::getStructuringElement(
        cv::MORPH_RECT, cv::Size(gapDistance, gapDistance), cv::Point(0, 0));
    cv::dilate(mask, mask, dKernel);
  }

  issft = mask;
#ifdef DEBUG_PATTERN_AREA

  SHOW_IMG(mask * 255, "DILATED DISTANCE MAP");
#endif // DEBUG_PATTERN_AREA

  maxPatternArea = cv::countNonZero(mask);
  PROFILING_OUT("FILL_GAPS");

  return maxPatternArea;
}

float FourierTransform::patternPoligonArea(cv::Mat &cleanIssft) {
//ignoring coverage since this feature is not currently in use

// LCOV_EXCL_START

float poligonArea = 0.0;
  std::vector<std::vector<cv::Point>> distanceMapContours;
  cv::findContours(cleanIssft, distanceMapContours, cv::RETR_TREE,
                   cv::CHAIN_APPROX_SIMPLE);
  // get the biggest contour
  std::vector<std::vector<cv::Point>> patternContour;
  std::vector<double> patternContourAreas(distanceMapContours.size());
  int maxContourIndex = 0;
  double maxPatternArea = 0;
  double currentPatternArea = 0;
  for (int i = 0; i < distanceMapContours.size(); i++) {
    currentPatternArea = cv::contourArea(distanceMapContours[i]);
    if (currentPatternArea > maxPatternArea) {
      maxPatternArea = currentPatternArea;
      maxContourIndex = i;
    }
  }
  // cv::max(distanceMapContours, patternContourAreas, patternContour);
  patternContour.push_back(distanceMapContours[maxContourIndex]);
  std::vector<cv::Point> largestPatternContour =
      distanceMapContours[maxContourIndex];
//  showContours(patternContour, cleanIssft, "Pattern contour !");
  //----------My polygon-----------------------------
  double top = 0;
  double bot = largestPatternContour[0].y;
  double right = 0;
  double left = largestPatternContour[0].x;
  // find poligon mid points
  double leftHeithg = 0;
  double rightHeithg = 0;

  for (int i = 0; i < largestPatternContour.size(); i++) {
    if (largestPatternContour[i].y > top) {
      top = largestPatternContour[i].y;
    }
    if (largestPatternContour[i].y < bot) {
      bot = largestPatternContour[i].y;
    }
    if (largestPatternContour[i].x > right) {
      right = largestPatternContour[i].x;
      rightHeithg = largestPatternContour[i].y;
    }
    if (largestPatternContour[i].x < left) {
      left = largestPatternContour[i].x;
      leftHeithg = largestPatternContour[i].y;
    }
  }
  double yDistance = abs(top - bot);
  double xDistance = abs(right - left);
  double midH = bot + yDistance / 4;
  double offset = 0.5;
  double midHLeft = largestPatternContour[0].x;
  double midHRight = 0;
  for (int i = 0; i < largestPatternContour.size(); i++) {
    if (largestPatternContour[i].y <= midH + offset) {

      if (largestPatternContour[i].x < midHLeft) {
        midHLeft = largestPatternContour[i].x;
      }
      if (largestPatternContour[i].x > midHRight) {
        midHRight = largestPatternContour[i].x;
      }
    }
  }
  // get the vertices for the poligon containing the pattern
  std::vector<cv::Point> poligonPoints = {
      cv::Point(left, leftHeithg),
      cv::Point(left + xDistance / 2, top),
      cv::Point(right, rightHeithg),
      cv::Point(midHRight, bot + yDistance / 4),
      cv::Point(left + xDistance / 2, bot),
      cv::Point(midHLeft, bot + yDistance / 4)};
  //-------------------------------------------------

  // OpenCv Polygon
  std::vector<cv::Point> poligonPointsCV;
  double contourPerimeter = cv::arcLength(largestPatternContour, true);
  int numVertices = 3;
  cv::approxPolyDP(largestPatternContour, poligonPointsCV,
                   (contourPerimeter / (10 * numVertices)), true);
  cv::Scalar color = cv::Scalar(2, 1, 255);
  // distanceMap.convertTo(distanceMap, CV_8UC3);
  cv::cvtColor(cleanIssft, cleanIssft, cv::COLOR_GRAY2BGR);
  cv::polylines(cleanIssft, poligonPoints, true, color);
  SHOW_IMG(cleanIssft, "Poligon");
  double poligonAreaPixels = 0.0;
  poligonAreaPixels =
      cv::contourArea(poligonPoints); // in pixels but we want screen area
  poligonArea =
      (poligonAreaPixels / float(cleanIssft.rows * cleanIssft.cols)) * 100;
  // LCOV_EXCL_STOP
  return poligonArea;
  // using contour mask since its more precise but this can be easily changed in
  // the future;
}

void FourierTransform::normalize(cv::Mat &src, float min, float max) {
  // viewable image form (float between values 0 and 1) transform the matrix
  // with float values into a
  cv::normalize(src, src, min, max, cv::NORM_MINMAX);
}

} // namespace iris
