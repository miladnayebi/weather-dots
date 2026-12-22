# Weather Dots

A dot-matrix weather station for ESP-Mosaico. It shows the weather where the
board is, from Open-Meteo (free, no API key), on three screens you swipe
between.

## Features

- **Now:** the city, an icon for the sky, the temperature and today's high and
  low. Around the edge, a ring of 12 dots laid out like a clock face, one for
  each of the next 12 hours: a white dot marks this hour, orange dots mean rain
  is likely (50% or more) and grey dots mean it may rain (20% or more). A note
  says when: "Rain now", "Rain 19:00" or "Dry next 12 h".
- **Next 12 hours:** the temperature as a dot chart, with the chance of rain in
  orange columns below it.
- **4 days:** each day's icon, low and high, as bars on one shared scale.
- **Finds your city** from the internet connection, or tap the city name to
  pick one of 143 cities around the world.
- **Tap the icon or the temperature** to update now. The forecast also updates
  every 15 minutes.
- **Works offline:** the last forecast stays on screen after a restart or when
  the network drops, marked with its update time.
- **Settings** (swipe up from the bottom edge): Fahrenheit, Auto-rotate (the
  motion sensor keeps the top on top) and Dim screen (follows the board's Vibe
  Mode brightness and screen timeout).

## Good to know

- Set up Wi-Fi in Vibe Mode first; without it the app shows "No Wi-Fi".
- The automatic city comes from your internet connection's location, which can
  be a nearby city. Pick a city by hand if it is wrong.
- Weather data by [Open-Meteo.com](https://open-meteo.com/) (CC BY 4.0).

---

# 点阵天气

ESP-Mosaico 点阵天气站。显示设备所在地的天气，数据来自 Open-Meteo（免费，无需 API 密钥），共三屏，左右滑动切换。

## 功能

- **当前：** 城市、天气图标、当前气温以及今天的最高和最低气温。屏幕边缘一圈 12 个点，像钟面一样对应接下来 12 小时：白点表示当前小时，橙点表示很可能下雨（50% 以上），灰点表示可能下雨（20% 以上）。下方提示何时下雨，例如 "Rain 19:00" 或 "Dry next 12 h"。
- **未来 12 小时：** 点阵气温曲线，下方橙色柱表示降雨概率。
- **4 天预报：** 每天的天气图标、最低和最高气温，按同一刻度显示。
- **自动定位**所在城市，或点按城市名从全球 143 个城市中选择。
- **点按图标或气温**立即更新；预报每 15 分钟自动更新。
- **离线可用：** 重启或断网后仍显示上次的预报，并标明更新时间。
- **设置**（从底部边缘上滑）：华氏度、自动旋转（运动传感器保持画面朝上）和屏幕变暗（跟随 Vibe Mode 中的亮度和屏幕超时）。

## 注意

- 请先在 Vibe Mode 中设置 Wi-Fi，否则会显示 "No Wi-Fi"。
- 自动定位基于网络连接的位置，可能显示为附近的城市；如不准确，可手动选择城市。
- 天气数据来自 [Open-Meteo.com](https://open-meteo.com/)（CC BY 4.0）。
