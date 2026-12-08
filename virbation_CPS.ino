//建立數位孿生系統 
//https://gemini.google.com/app/51c4efea9cbbef4e?hl=zh-TW 
#define BLYNK_TEMPLATE_ID "TMPL6xehbR8ym"
#define BLYNK_TEMPLATE_NAME "Quickstart Template"
#define BLYNK_AUTH_TOKEN "vsVt7s2ekCN3-0WYxef90jFYxuduEgcX"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <arduinoFFT.h>
#include <math.h>

// --- 硬體與採樣參數設定 ---
const int SENSOR_PIN = 34;          // A227 類比輸出腳位 (建議使用 ADC1: GPIO 32~39)
const uint16_t SAMPLES = 1024;      // 採樣點數 (必須為 2 的次方)
const double SAMPLING_FREQ = 2048.0;// 採樣頻率 (Hz)，對應頻率解析度 2 Hz (符合 427.73 Hz 區間)

char ssid[] = "husthung";
char pass[] = "ma2553968";

double vReal[SAMPLES];
double vImag[SAMPLES];
uint16_t rawADC[SAMPLES];

ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, SAMPLES, SAMPLING_FREQ);

// --- 數位孿生預訓練模型參數 (由 feature_normal.csv 匯出) ---
// 特徵順序: [X1_RMS, X2_Peak, X3_PeakToPeak, X5_Kurtosis, X6_Skewness, X7_CrestFactor, X8_MAV, X10_FFT_Mag]
const int NUM_FEATURES = 8;
const double DT_THRESHOLD = 4.7134; // 3-Sigma 異常判定閾值

const double FEATURE_MEAN[NUM_FEATURES] = {
  401.124846, 1196.456519, 1587.850000, 3.372118,
  1.118568,   2.982572,    315.250830,  354.438611
};

const double FEATURE_STD[NUM_FEATURES] = {
  4.492837, 28.424344, 30.578219, 0.034672,
  0.011443, 0.053122,  5.146411,  3.730295
};

// 8x8 逆協方差矩陣 (Precision Matrix)
const double PRECISION_MATRIX[NUM_FEATURES][NUM_FEATURES] = {
  { 3016.429347, -6383.868982,   106.417801,  -99.761123,   88.762360,   4729.646592,  -26.956178, -32.938053},
  {-6383.868982, 17402.189342, -2043.153100,  462.448202, -518.368143, -11682.730710, -873.516854,  61.497318},
  {  106.417801, -2043.153100,   969.530906, -163.335301,  195.755973,    872.124863,  390.806890, -10.613975},
  {  -99.761123,   462.448202,  -163.335301,   44.161560,  -44.690728,   -238.375947,  -47.237191,   8.524010},
  {   88.762360,  -518.368143,   195.755973,  -44.690728,   48.927307,    257.335025,   66.392246,  -6.514589},
  { 4729.646592,-11682.730710,   872.124863, -238.375947,  257.335025,   8186.596555,  386.138520, -39.771777},
  {  -26.956178,  -873.516854,   390.806890,  -47.237191,   66.392246,    386.138520,  241.834332,   4.872784},
  {  -32.938053,    61.497318,   -10.613975,    8.524010,   -6.514589,    -39.771777,    4.872784,   4.573458}
};

unsigned long lastAlertMillis = 0;

// --- 1. 數位孿生馬氏距離推論函數 ---
double computeMahalanobisDistance(const double feat[NUM_FEATURES]) {
  double z[NUM_FEATURES];
  for (int i = 0; i < NUM_FEATURES; i++) {
    z[i] = (feat[i] - FEATURE_MEAN[i]) / FEATURE_STD[i];
  }

  double distSq = 0.0;
  for (int i = 0; i < NUM_FEATURES; i++) {
    double rowSum = 0.0;
    for (int j = 0; j < NUM_FEATURES; j++) {
      rowSum += PRECISION_MATRIX[i][j] * z[j];
    }
    distSq += z[i] * rowSum;
  }
  return (distSq > 0.0) ? sqrt(distSq) : 0.0;
}

// --- 2. 採集 A227 訊號並萃取時頻域特徵 ---
void acquireAndAnalyze() {
  unsigned long samplingPeriodUs = round(1000000.0 / SAMPLING_FREQ);
  uint16_t adcMin = 4095;
  uint16_t adcMax = 0;
  double sumRaw = 0.0;

  // 高速精準採樣
  for (int i = 0; i < SAMPLES; i++) {
    unsigned long t0 = micros();
    uint16_t val = analogRead(SENSOR_PIN);
    rawADC[i] = val;
    sumRaw += val;
    if (val < adcMin) adcMin = val;
    if (val > adcMax) adcMax = val;
    while (micros() - t0 < samplingPeriodUs) {}
  }

  double dcOffset = sumRaw / SAMPLES;
  double sumSq = 0.0, sumAbs = 0.0, sumCube = 0.0, sumQuad = 0.0;
  double peakVal = 0.0;

  // 計算去直流偏置後的時域統計量
  for (int i = 0; i < SAMPLES; i++) {
    double x = (double)rawADC[i] - dcOffset;
    vReal[i] = x;
    vImag[i] = 0.0;

    double absX = fabs(x);
    if (absX > peakVal) peakVal = absX;

    double x2 = x * x;
    sumAbs  += absX;
    sumSq   += x2;
    sumCube += x2 * x;
    sumQuad += x2 * x2;
  }

  double rms = sqrt(sumSq / SAMPLES);
  double mav = sumAbs / SAMPLES;
  double variance = sumSq / SAMPLES;
  double stdDev = sqrt(variance);
  double skewness = (sumCube / SAMPLES) / pow(stdDev, 3);
  double kurtosis = (sumQuad / SAMPLES) / (variance * variance);
  double crestFactor = (rms > 0) ? (peakVal / rms) : 0.0;
  double peakToPeak = (double)(adcMax - adcMin);

  // 計算 FFT 主頻能量 (X10_FFT_Magnitude)
  FFT.windowing(FFTWindow::Hamming, FFTDirection::Forward);
  FFT.compute(FFTDirection::Forward);
  FFT.complexToMagnitude();
  
  double fftPeakMag = 0.0;
  double fftPeakHz = 0.0;
  // 略過 DC 分量 (index 0~2)，搜尋主頻峰值
  for (int i = 3; i < SAMPLES / 2; i++) {
    if (vReal[i] > fftPeakMag) {
      fftPeakMag = vReal[i];
      fftPeakHz = (i * SAMPLING_FREQ) / SAMPLES;
    }
  }
  // 依採樣點數正規化幅值以對齊訓練特徵尺度
  double normFftMag = fftPeakMag / (SAMPLES / 2.0);

  // 組合 8 維特徵向量並執行數位孿生推論
  double features[NUM_FEATURES] = {
    rms, peakVal, peakToPeak, kurtosis,
    skewness, crestFactor, mav, normFftMag
  };

  double mDist = computeMahalanobisDistance(features);
  double excess = max(0.0, mDist - DT_THRESHOLD);
  double healthIndex = constrain(100.0 * exp(-0.05 * excess), 0.0, 100.0);

  bool isAnomaly = (mDist > DT_THRESHOLD);
  bool isSaturated = (adcMax >= 4095 || peakToPeak >= 4095);

  int statusCode = 0;
  String statusText = "NORMAL: 設備運轉健康";
  if (isSaturated) {
    statusCode = 2;
    statusText = "WARNING: 感測器飽和 (4095) + 衝擊異常";
  } else if (isAnomaly) {
    statusCode = 1;
    statusText = "ANOMALY: 衝擊異常 (Kurt=" + String(kurtosis, 1) + ")";
  }

  // 序列埠輸出除錯資訊
  Serial.printf("[DT] HI: %.1f%% | Dist: %.2f | RMS: %.1f | Kurt: %.2f | P2P: %.0f | %s\n",
                healthIndex, mDist, rms, kurtosis, peakToPeak, statusText.c_str());

  // 同步更新至 Blynk 虛擬腳位 (V0 ~ V5)
  if (Blynk.connected()) {
    Blynk.virtualWrite(V0, round(healthIndex * 10) / 10.0);
    Blynk.virtualWrite(V1, statusCode);
    Blynk.virtualWrite(V2, round(rms * 100) / 100.0);
    Blynk.virtualWrite(V3, round(kurtosis * 100) / 100.0);
    Blynk.virtualWrite(V4, (int)peakToPeak);
    Blynk.virtualWrite(V5, statusText);

    // 觸發 Blynk 手機推播告警 (每 30 秒防抖動冷卻)
    if (isAnomaly && (millis() - lastAlertMillis > 30000)) {
      Blynk.logEvent("anomaly_alert", "健康度降至 " + String(healthIndex, 1) + "%！" + statusText);
      lastAlertMillis = millis();
    }
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12); // 設定 ESP32 ADC 為 12-bit (0~4095)
  analogSetAttenuation(ADC_11db); // 支援 0 ~ 3.3V 輸入範圍

  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);
}

void loop() {
  Blynk.run();
  acquireAndAnalyze();
  delay(500); // 約每秒執行一次完整採樣與推論週期
}