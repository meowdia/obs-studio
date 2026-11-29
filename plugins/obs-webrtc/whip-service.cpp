#include "whip-service.h"

#include <string_view>

const char *audio_codecs[] = {"opus", nullptr};
const char *video_codecs[] = {"h264", "hevc", "av1", nullptr};

WHIPService::WHIPService(obs_data_t *settings, obs_service_t *) : server(), bearer_token()
{
	Update(settings);
}

void WHIPService::Update(obs_data_t *settings)
{
	server = obs_data_get_string(settings, "server");
	bearer_token = obs_data_get_string(settings, "bearer_token");
}

obs_properties_t *WHIPService::Properties()
{
	obs_properties_t *ppts = obs_properties_create();

	obs_properties_add_text(ppts, "server", "URL", OBS_TEXT_DEFAULT);
	obs_properties_add_text(ppts, "bearer_token", obs_module_text("Service.BearerToken"), OBS_TEXT_PASSWORD);

	return ppts;
}

void WHIPService::DisableBFrames(obs_data_t *video_settings)
{
	obs_data_set_int(video_settings, "bf", 0);
	obs_data_set_bool(video_settings, "bframes", false);

	// x264 parses custom options after applying the encoder's B-frame setting.
	std::string x264_opts = obs_data_get_string(video_settings, "x264opts");
	constexpr std::string_view no_bframes = " bframes=0";
	if (!x264_opts.empty() && x264_opts != "bframes=0" &&
	    (x264_opts.size() < no_bframes.size() ||
	     x264_opts.compare(x264_opts.size() - no_bframes.size(), no_bframes.size(), no_bframes) != 0)) {
		x264_opts += no_bframes;
		obs_data_set_string(video_settings, "x264opts", x264_opts.c_str());
	}

	// NVENC exposes its frame interval in custom options. Intervals 0 and 1 already omit B-frames.
	std::string nvenc_opts = " ";
	nvenc_opts += obs_data_get_string(video_settings, "opts");
	constexpr std::string_view frame_interval = " frameIntervalP=";
	const auto option = nvenc_opts.rfind(frame_interval);
	if (option != std::string::npos) {
		const auto value_start = option + frame_interval.size();
		const auto value = std::string_view(nvenc_opts).substr(value_start);
		const auto interval = value.substr(0, value.find(' '));
		if (interval != "0" && interval != "1") {
			nvenc_opts += " frameIntervalP=1";
			obs_data_set_string(video_settings, "opts", nvenc_opts.c_str() + 1);
		}
	}
}

void WHIPService::ApplyEncoderSettings(obs_data_t *video_settings, obs_data_t *)
{
	// For now, ensure maximum compatibility with webrtc peers
	if (video_settings) {
		DisableBFrames(video_settings);
		obs_data_set_bool(video_settings, "repeat_headers", true);
	}
}

const char *WHIPService::GetConnectInfo(enum obs_service_connect_info type)
{
	switch (type) {
	case OBS_SERVICE_CONNECT_INFO_SERVER_URL:
		return server.c_str();
	case OBS_SERVICE_CONNECT_INFO_BEARER_TOKEN:
		return bearer_token.c_str();
	default:
		return nullptr;
	}
}

bool WHIPService::CanTryToConnect()
{
	return !server.empty();
}

void register_whip_service()
{
	struct obs_service_info info = {};

	info.id = "whip_custom";
	info.get_name = [](void *) -> const char * {
		return obs_module_text("Service.Name");
	};
	info.create = [](obs_data_t *settings, obs_service_t *service) -> void * {
		return new WHIPService(settings, service);
	};
	info.destroy = [](void *priv_data) {
		delete static_cast<WHIPService *>(priv_data);
	};
	info.update = [](void *priv_data, obs_data_t *settings) {
		static_cast<WHIPService *>(priv_data)->Update(settings);
	};
	info.get_properties = [](void *) -> obs_properties_t * {
		return WHIPService::Properties();
	};
	info.get_protocol = [](void *) -> const char * {
		return "WHIP";
	};
	info.get_url = [](void *priv_data) -> const char * {
		return static_cast<WHIPService *>(priv_data)->server.c_str();
	};
	info.get_output_type = [](void *) -> const char * {
		return "whip_output";
	};
	info.apply_encoder_settings = [](void *, obs_data_t *video_settings, obs_data_t *audio_settings) {
		WHIPService::ApplyEncoderSettings(video_settings, audio_settings);
	};
	info.get_supported_video_codecs = [](void *) -> const char ** {
		return video_codecs;
	};
	info.get_supported_audio_codecs = [](void *) -> const char ** {
		return audio_codecs;
	};
	info.can_try_to_connect = [](void *priv_data) -> bool {
		return static_cast<WHIPService *>(priv_data)->CanTryToConnect();
	};
	info.get_connect_info = [](void *priv_data, uint32_t type) -> const char * {
		return static_cast<WHIPService *>(priv_data)->GetConnectInfo((enum obs_service_connect_info)type);
	};
	obs_register_service(&info);
}
