/******************************************************************************
    Copyright (C) 2025 by Sean DuBois <sean@pion.ly>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/
#pragma once

#include <obs.hpp>
#include <util/config-file.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct WHIPSimulcastEncoders {
public:
	static std::string LayerKey(const char *setting, size_t layer)
	{
		return "WHIPSimulcast" + std::string(setting) + std::to_string(layer);
	}

	static bool ParseResolution(const char *resolution, uint32_t &width, uint32_t &height)
	{
		unsigned int w, h;
		char trailing;
		if (!resolution || std::sscanf(resolution, "%4ux%4u%c", &w, &h, &trailing) != 2 || w < 2 || w > 9998 ||
		    w % 2 != 0 || h < 2 || h > 9998 || h % 2 != 0) {
			return false;
		}
		width = w;
		height = h;
		return true;
	}

	bool Create(config_t *config, const char *encoderId, obs_scale_type rescaleFilter, uint32_t outputWidth,
		    uint32_t outputHeight)
	{
		if (rescaleFilter == OBS_SCALE_DISABLE) {
			rescaleFilter = OBS_SCALE_BICUBIC;
		}

		const auto totalLayers = static_cast<uint32_t>(std::clamp<int64_t>(
			config_get_int(config, "Stream1", "WHIPSimulcastTotalLayers"), 1, MAX_OUTPUT_VIDEO_ENCODERS));
		if (totalLayers <= 1) {
			return true;
		}

		auto widthStep = outputWidth / totalLayers;
		auto heightStep = outputHeight / totalLayers;

		for (uint32_t layer = 1; layer < totalLayers; layer++) {
			const auto step = totalLayers - layer;
			uint32_t width = widthStep * step / 2 * 2;
			uint32_t height = heightStep * step / 2 * 2;
			const char *resolution =
				config_get_string(config, "Stream1", LayerKey("Resolution", layer).c_str());
			ParseResolution(resolution, width, height);

			const char *layerEncoder =
				config_get_string(config, "Stream1", LayerKey("Encoder", layer).c_str());
			if (!layerEncoder || !*layerEncoder ||
			    obs_get_encoder_type(layerEncoder) != OBS_ENCODER_VIDEO) {
				layerEncoder = encoderId;
			}

			const auto encoderName = "whip_simulcast_" + std::to_string(step);
			auto whip_simulcast_encoder =
				obs_video_encoder_create(layerEncoder, encoderName.c_str(), nullptr, nullptr);

			if (whip_simulcast_encoder) {
				obs_encoder_set_video(whip_simulcast_encoder, obs_get_video());
				obs_encoder_set_scaled_size(whip_simulcast_encoder, width, height);
				obs_encoder_set_gpu_scale_type(whip_simulcast_encoder, rescaleFilter);
				whipSimulcastEncoders.push_back(whip_simulcast_encoder);
				obs_encoder_release(whip_simulcast_encoder);
			} else {
				blog(LOG_WARNING, "Failed to create WHIP simulcast encoder '%s' for layer %u",
				     layerEncoder, layer + 1);
				return false;
			}
		}
		return true;
	}

	void Update(obs_encoder_t *primary, obs_data_t *videoSettings, int64_t videoBitrate)
	{
		auto bitrateStep = videoBitrate / static_cast<int64_t>(whipSimulcastEncoders.size() + 1);
		for (auto &whipSimulcastEncoder : whipSimulcastEncoders) {
			videoBitrate -= bitrateStep;
			OBSDataAutoRelease layerSettings = obs_data_create();
			if (strcmp(obs_encoder_get_id(primary), obs_encoder_get_id(whipSimulcastEncoder)) == 0) {
				obs_data_apply(layerSettings, videoSettings);
			} else {
				obs_data_set_string(layerSettings, "rate_control", "CBR");
				obs_data_set_int(layerSettings, "keyint_sec",
						 obs_data_get_int(videoSettings, "keyint_sec"));
			}
			if (videoBitrate > 0) {
				obs_data_set_int(layerSettings, "bitrate", videoBitrate);
			}
			obs_encoder_update(whipSimulcastEncoder, layerSettings);
		}
	}

	void SetVideoFormat(enum video_format format)
	{
		for (auto enc : whipSimulcastEncoders) {
			obs_encoder_set_preferred_video_format(enc, format);
		}
	}

	void SetStreamOutput(obs_output_t *streamOutput)
	{
		for (size_t i = 0; i < whipSimulcastEncoders.size(); i++) {
			obs_output_set_video_encoder2(streamOutput, whipSimulcastEncoders[i], i + 1);
		}
		for (size_t i = whipSimulcastEncoders.size() + 1;
		     i < MAX_OUTPUT_VIDEO_ENCODERS && obs_output_get_video_encoder2(streamOutput, i); i++) {
			obs_output_set_video_encoder2(streamOutput, nullptr, i);
		}
	}

private:
	std::vector<OBSEncoder> whipSimulcastEncoders;
};
