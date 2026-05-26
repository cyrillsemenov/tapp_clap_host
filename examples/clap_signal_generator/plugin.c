#include <string.h>
// #include <math.h>
#include <stdbool.h>

#include "tapp_api.h"
#include "../../clap/clap.h"

#define PI 3.14159265358979323846

static void int_to_str(int val, char* buf, int buf_size) {
    if (buf_size < 2) return;
    int neg = 0;
    if (val < 0) { neg = 1; val = -val; }
    
    char tmp[16];
    int i = 0;
    do {
        tmp[i++] = '0' + (val % 10);
        val /= 10;
    } while (val > 0 && i < 15);
    
    int j = 0;
    if (neg && j < buf_size - 1) buf[j++] = '-';
    while (i > 0 && j < buf_size - 1) buf[j++] = tmp[--i];
    buf[j] = '\0';
}

static void float_to_str(double val, int decimals, char* buf, int buf_size) {
    if (buf_size < 4) return;
    
    int neg = 0;
    if (val < 0) { neg = 1; val = -val; }
    
    int int_part = (int)val;
    double frac = val - int_part;
    
    // Compute fractional part as integer
    int frac_int = 0;
    for (int d = 0; d < decimals; d++) {
        frac *= 10;
        frac_int = frac_int * 10 + (int)frac % 10;
    }
    
    char int_buf[12], frac_buf[8];
    int_to_str(int_part, int_buf, sizeof(int_buf));
    int_to_str(frac_int, frac_buf, sizeof(frac_buf));
    
    // Build output
    int j = 0;
    if (neg && j < buf_size - 1) buf[j++] = '-';
    for (int i = 0; int_buf[i] && j < buf_size - 1; i++) buf[j++] = int_buf[i];
    if (decimals > 0 && j < buf_size - 1) {
        buf[j++] = '.';
        // Pad with zeros if needed
        int frac_len = 0;
        for (int i = 0; frac_buf[i]; i++) frac_len++;
        for (int i = frac_len; i < decimals && j < buf_size - 1; i++) buf[j++] = '0';
        for (int i = 0; frac_buf[i] && j < buf_size - 1; i++) buf[j++] = frac_buf[i];
    }
    buf[j] = '\0';
}

static inline double sin(double x) {
    // Normalize to [-PI, PI]
    while (x > PI) x -= 2.0 * PI;
    while (x < -PI) x += 2.0 * PI;
    
    // Taylor series: sin(x) ≈ x - x³/6 + x⁵/120 - x⁷/5040
    double x2 = x * x;
    double x3 = x2 * x;
    double x5 = x3 * x2;
    double x7 = x5 * x2;
    return x - (x3 / 6.0) + (x5 / 120.0) - (x7 / 5040.0);
}

// Fast exp approximation using limited Taylor series
static inline double exp(double x) {
    // Clamp to avoid overflow
    if (x > 20.0) x = 20.0;
    if (x < -20.0) return 0.0;
    
    // Taylor series: e^x ≈ 1 + x + x²/2 + x³/6 + x⁴/24 + x⁵/120 + x⁶/720
    double sum = 1.0;
    double term = 1.0;
    for (int i = 1; i <= 12; i++) {
        term *= x / i;
        sum += term;
    }
    return sum;
}

// Natural log approximation
static inline double log(double x) {
    if (x <= 0.0) return -1e10;  // Return large negative for invalid input
    
    // Use the identity: ln(x) = 2 * atanh((x-1)/(x+1))
    // For better convergence, scale x to near 1
    int exp = 0;
    while (x > 2.0) { x *= 0.5; exp++; }
    while (x < 0.5) { x *= 2.0; exp--; }
    
    // Now x is in [0.5, 2], use series around 1
    double y = (x - 1.0) / (x + 1.0);
    double y2 = y * y;
    double result = y * (2.0 + y2 * (2.0/3.0 + y2 * (2.0/5.0 + y2 * (2.0/7.0 + y2 * 2.0/9.0))));
    
    return result + exp * 0.693147180559945;  // ln(2)
}

// log10(x) = ln(x) / ln(10)
static inline double log10(double x) {
    return log(x) * 0.434294481903252;  // 1/ln(10)
}

// pow(base, exp) = e^(exp * ln(base))
static inline double pow(double base, double exponent) {
    if (base <= 0.0) {
        if (exponent == 0.0) return 1.0;
        return 0.0;
    }
    return exp(exponent * log(base));
}

enum {
    kParamFreq = 0,
    kParamShape,
    kParamWidth,
    kParamAmp,
    kParam1,
    kParam2,
    kParam3,
    kParam4,
    kParam5,
    kParam6,
    kParam7,
    kParam8,
    kParam9,
    kParam10,
    kParam11,
    kParam12,
    kParam13,
    kParam14,
    kParam15,
    kNumParams
};

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    
    // Process State
    double sample_rate;
    double phase;
    
    // Parameters
    double param_freq;
    double param_shape;
    double param_width;
    double param_amp;
} my_plug_t;

//------------------------------------------------------------------------
// Descriptor
//------------------------------------------------------------------------
static const clap_plugin_descriptor_t s_my_plug_desc = {
    .clap_version = CLAP_VERSION_INIT,
    .id = "com.bedtime.clap-signal-generator",
    .name = "CLAP Signal Generator",
    .vendor = "Bedtime.",
    .url = "https://b.edti.me",
    .manual_url = "",
    .support_url = "",
    .version = "1.0.0",
    .description = "Simple Signal Generator",
    .features = (const char *[]){CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_STEREO, CLAP_PLUGIN_FEATURE_NOTE_EFFECT, NULL},
};

//------------------------------------------------------------------------
// Parameter Extension
//------------------------------------------------------------------------
static uint32_t my_plug_params_count(const clap_plugin_t *plugin) {
    return kNumParams;
}

static bool my_plug_params_get_info(const clap_plugin_t *plugin, uint32_t param_index, clap_param_info_t *info) {
    switch (param_index) {
        case kParamFreq:
            info->id = kParamFreq;
            strncpy(info->name, "Frequency", CLAP_NAME_SIZE);
            strncpy(info->module, "Oscillator", CLAP_PATH_SIZE);
            info->min_value = 0.0;
            info->max_value = 1.0;
            info->default_value = 0.5;
            info->flags = CLAP_PARAM_IS_AUTOMATABLE;
            break;
        case kParamShape:
            info->id = kParamShape;
            strncpy(info->name, "Shape", CLAP_NAME_SIZE);
            strncpy(info->module, "Oscillator", CLAP_PATH_SIZE);
            info->min_value = 0.0;
            info->max_value = 3.0;
            info->default_value = 0.0;
            info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
            break;
        case kParamWidth:
            info->id = kParamWidth;
            strncpy(info->name, "Width", CLAP_NAME_SIZE);
            strncpy(info->module, "Oscillator", CLAP_PATH_SIZE);
            info->min_value = 0.0;
            info->max_value = 1.0;
            info->default_value = 0.5;
            info->flags = CLAP_PARAM_IS_AUTOMATABLE;
            break;
        case kParamAmp:
            info->id = kParamAmp;
            strncpy(info->name, "Amplitude", CLAP_NAME_SIZE);
            strncpy(info->module, "Output", CLAP_PATH_SIZE);
            info->min_value = 0.0;
            info->max_value = 1.0;
            info->default_value = 0.5;
            info->flags = CLAP_PARAM_IS_AUTOMATABLE;
            break;
        default:
            info->id = param_index;
            // snprintf(info->name, CLAP_NAME_SIZE, "Parameter %d", param_index);
            strncpy(info->name, "Param ", CLAP_NAME_SIZE);
            // Append number (simple concat)
            char num_buf[8];
            int_to_str(param_index, num_buf, sizeof(num_buf));
            int len = 6; // "Param "
            for (int i = 0; num_buf[i] && len < CLAP_NAME_SIZE - 1; i++) {
                info->name[len++] = num_buf[i];
            }
            info->name[len] = '\0';
            strncpy(info->module, "Dummy", CLAP_PATH_SIZE);
            info->min_value = 0.0;
            info->max_value = 1.0;
            info->default_value = 0.5;
            info->flags = CLAP_PARAM_IS_AUTOMATABLE;
            break;
            return false;
    }
    return true;
}

static bool my_plug_params_get_value(const clap_plugin_t *plugin, clap_id param_id, double *out_value) {
    my_plug_t *plug = (my_plug_t *)plugin->plugin_data;
    switch (param_id) {
        case kParamFreq: *out_value = plug->param_freq; break;
        case kParamShape: *out_value = plug->param_shape; break;
        case kParamWidth: *out_value = plug->param_width; break;
        case kParamAmp: *out_value = plug->param_amp; break;
        default: return false;
    }
    return true;
}

static bool my_plug_params_value_to_text(const clap_plugin_t *plugin, clap_id param_id, double value, char *out_buffer, uint32_t out_buffer_capacity) {
    switch (param_id) {
        case kParamFreq: {
            double freq = 20.0 * pow(1000.0, value);
            // snprintf(out_buffer, out_buffer_capacity, "%.1f Hz", freq);
            float_to_str(freq, 1, out_buffer, out_buffer_capacity);
            int len = 0;
            while (out_buffer[len]) len++;
            if (len + 3 < (int)out_buffer_capacity) {
                out_buffer[len++] = ' ';
                out_buffer[len++] = 'H';
                out_buffer[len++] = 'z';
                out_buffer[len] = '\0';
            }
            break;
        }
        case kParamShape: {
            int shape = (int)value;
            if(shape > 3) shape = 3;
            if(shape < 0) shape = 0;
            const char* names[] = {"Sine", "Tri", "Saw", "Square"};
            strncpy(out_buffer, names[shape], out_buffer_capacity);
            break;
        }
        case kParamWidth:
        case kParamAmp:
            // snprintf(out_buffer, out_buffer_capacity, "%.2f", value);
            float_to_str(value, 2, out_buffer, out_buffer_capacity);
            break;
        default: return false;
    }
    return true;
}

static bool my_plug_params_text_to_value(const clap_plugin_t *plugin, clap_id param_id, const char *param_value_text, double *out_value) {
    // Simplified parsing
    return false;
}

static void my_plug_params_flush(const clap_plugin_t *plugin, const clap_input_events_t *in, const clap_output_events_t *out) {
    // Process parameter events outside of audio processing loop if needed
}

static const clap_plugin_params_t s_my_plug_params = {
    .count = my_plug_params_count,
    .get_info = my_plug_params_get_info,
    .get_value = my_plug_params_get_value,
    .value_to_text = my_plug_params_value_to_text,
    .text_to_value = my_plug_params_text_to_value,
    .flush = my_plug_params_flush,
};

//------------------------------------------------------------------------
// Core Plugin Implementation
//------------------------------------------------------------------------
static bool my_plug_init(const struct clap_plugin *plugin) {
    return true;
}

static void my_plug_destroy(const struct clap_plugin *plugin) {
    os_free(plugin->plugin_data);
}

static bool my_plug_activate(const struct clap_plugin *plugin,
                             double                    sample_rate,
                             uint32_t                  min_frames_count,
                             uint32_t                  max_frames_count) {
    my_plug_t *plug = (my_plug_t *)plugin->plugin_data;
    plug->sample_rate = sample_rate;
    return true;
}

static void my_plug_deactivate(const struct clap_plugin *plugin) {}

static bool my_plug_start_processing(const struct clap_plugin *plugin) {
    return true;
}

static void my_plug_stop_processing(const struct clap_plugin *plugin) {}

static void my_plug_reset(const struct clap_plugin *plugin) {
    my_plug_t *plug = (my_plug_t *)plugin->plugin_data;
    plug->phase = 0.0;
}

static void my_plug_process_event(my_plug_t *plug, const clap_event_header_t *hdr) {
    if (hdr->space_id == CLAP_CORE_EVENT_SPACE_ID) {
        switch (hdr->type) {
            case CLAP_EVENT_PARAM_VALUE: {
                const clap_event_param_value_t *ev = (const clap_event_param_value_t *)hdr;
                switch (ev->param_id) {
                    case kParamFreq: plug->param_freq = ev->value; break;
                    case kParamShape: plug->param_shape = ev->value; break;
                    case kParamWidth: plug->param_width = ev->value; break;
                    case kParamAmp: plug->param_amp = ev->value; break;
                }
                break;
            }
            case CLAP_EVENT_NOTE_ON: {
                const clap_event_note_t *ev = (const clap_event_note_t *)hdr;
                double freq = 440.0 * pow(2.0, (ev->key - 69.0) / 12.0);
                double val = log10(freq / 20.0) / 3.0;
                if (val < 0.0) val = 0.0;
                if (val > 1.0) val = 1.0;

                plug->param_freq = val;
                break;
            }
        }
    }
}

static void my_plug_process_event_out(my_plug_t *plug, const clap_event_header_t *hdr, const clap_output_events_t *out_events) {
    if (hdr->space_id == CLAP_CORE_EVENT_SPACE_ID) {
        switch (hdr->type) {
             case CLAP_EVENT_NOTE_ON: {
                const clap_event_note_t *ev = (const clap_event_note_t *)hdr;
                double freq = 440.0 * pow(2.0, (ev->key - 69.0) / 12.0);
                double val = log10(freq / 20.0) / 3.0;
                if (val < 0.0) val = 0.0;
                if (val > 1.0) val = 1.0;
                
                plug->param_freq = val;
                
                if (out_events) {
                    clap_event_param_value_t out_ev;
                    out_ev.header.size = sizeof(out_ev);
                    out_ev.header.time = hdr->time;
                    out_ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    out_ev.header.type = CLAP_EVENT_PARAM_VALUE;
                    out_ev.header.flags = 0;
                    out_ev.param_id = kParamFreq;
                    out_ev.cookie = NULL;
                    out_ev.note_id = -1;
                    out_ev.port_index = -1;
                    out_ev.channel = -1;
                    out_ev.key = -1;
                    out_ev.value = val;
                    
                    out_events->try_push(out_events, &out_ev.header);
                }
                break;
            }
        }
    }
}

static clap_process_status my_plug_process(const struct clap_plugin *plugin, const clap_process_t *process) {
    my_plug_t *plug = (my_plug_t *)plugin->plugin_data;
    const uint32_t nframes = process->frames_count;
    const uint32_t nev = process->in_events->size(process->in_events);
    uint32_t ev_index = 0;
    uint32_t next_ev_frame = nev > 0 ? 0 : nframes;

    // Check if we have outputs
    if(process->audio_outputs_count == 0) return CLAP_PROCESS_CONTINUE;
    float **outputs = process->audio_outputs[0].data32;
    uint32_t output_channels = process->audio_outputs[0].channel_count;

    // We only support 32-bit float
    if (!outputs) return CLAP_PROCESS_CONTINUE;

    for (uint32_t i = 0; i < nframes;) {
        // Handle events
        while (ev_index < nev && next_ev_frame == i) {
            const clap_event_header_t *hdr = process->in_events->get(process->in_events, ev_index);
            if (hdr->time != i) {
                next_ev_frame = hdr->time;
                break;
            }
            my_plug_process_event(plug, hdr);
            // Also handle note events for midi tracking with output events
            if (hdr->type == CLAP_EVENT_NOTE_ON) {
                 my_plug_process_event_out(plug, hdr, process->out_events);
            }
            ++ev_index;
            if (ev_index == nev) {
                next_ev_frame = nframes;
                break;
            }
        }

        // Process samples until next event
        uint32_t end_frame = next_ev_frame;
        
        // Signal Generation Logic
        double freq = 20.0 * pow(1000.0, plug->param_freq);
        double inc = freq / plug->sample_rate;
        double power = pow(10.0, (plug->param_width - 0.5) * 2.0);
        double pw = 0.01 + 0.98 * plug->param_width;

        int shapeType = (int)plug->param_shape;
        if (shapeType > 3) shapeType = 3;
        if (shapeType < 0) shapeType = 0;

        for (; i < end_frame; ++i) {
            double out = 0.0;
            switch (shapeType) {
                case 0: // Sine
                    out = sin(pow(plug->phase, power) * 2.0 * PI);
                    break;
                case 1: // Triangle
                    {
                        double ph = pow(plug->phase, power);
                        out = (ph < 0.5) ? (4.0 * ph - 1.0) : (1.0 - 4.0 * (ph - 0.5));
                    }
                    break;
                case 2: // Saw
                    out = 2.0 * pow(plug->phase, power) - 1.0;
                    break;
                case 3: // Square
                    out = (plug->phase < pw) ? 1.0 : -1.0;
                    break;
            }

            plug->phase += inc;
            if (plug->phase >= 1.0) plug->phase -= 1.0;

            out *= plug->param_amp;

            for (uint32_t c = 0; c < output_channels; ++c) {
                if(outputs[c])
                    outputs[c][i] = (float)out;
            }
        }
    }

    return CLAP_PROCESS_CONTINUE;
}

//------------------------------------------------------------------------
// Audio Ports
//------------------------------------------------------------------------
static uint32_t my_plug_audio_ports_count(const clap_plugin_t *plugin, bool is_input) {
    return is_input ? 0 : 1;
}

static bool my_plug_audio_ports_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_audio_port_info_t *info) {
    if (is_input || index > 0) return false;
    
    info->id = 0;
    strncpy(info->name, "Main Output", CLAP_NAME_SIZE);
    info->flags = CLAP_AUDIO_PORT_IS_MAIN; // 64-bit support NOT flagged
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    
    return true;
}

static const clap_plugin_audio_ports_t s_my_plug_audio_ports = {
    .count = my_plug_audio_ports_count,
    .get = my_plug_audio_ports_get,
};

//------------------------------------------------------------------------
// Note Ports
//------------------------------------------------------------------------
static uint32_t my_plug_note_ports_count(const clap_plugin_t *plugin, bool is_input) {
    return is_input ? 1 : 0;
}

static bool my_plug_note_ports_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_note_port_info_t *info) {
    if (!is_input || index > 0) return false;
    
    info->id = 0;
    strncpy(info->name, "MIDI Input", CLAP_NAME_SIZE);
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    
    return true;
}

static const clap_plugin_note_ports_t s_my_plug_note_ports = {
    .count = my_plug_note_ports_count,
    .get = my_plug_note_ports_get,
};

//------------------------------------------------------------------------
// Latency
//------------------------------------------------------------------------
static uint32_t my_plug_latency_get(const clap_plugin_t *plugin) {
    return 0;
}

static const clap_plugin_latency_t s_my_plug_latency = {
    .get = my_plug_latency_get,
};

static const void *my_plug_get_extension(const struct clap_plugin *plugin, const char *id) {
    if (!strcmp(id, CLAP_EXT_PARAMS))
        return &s_my_plug_params;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS))
        return &s_my_plug_audio_ports;
    if (!strcmp(id, CLAP_EXT_NOTE_PORTS))
        return &s_my_plug_note_ports;
    if (!strcmp(id, CLAP_EXT_LATENCY))
        return &s_my_plug_latency;
    return NULL;
}

static void my_plug_on_main_thread(const struct clap_plugin *plugin) {}

clap_plugin_t *my_plug_create(const clap_host_t *host) {
    my_plug_t *p = os_malloc(sizeof(*p));
    if (!p) return NULL;
    memset(p, 0, sizeof(*p));
    p->host = host;
    p->plugin.desc = &s_my_plug_desc;
    p->plugin.plugin_data = p;
    p->plugin.init = my_plug_init;
    p->plugin.destroy = my_plug_destroy;
    p->plugin.activate = my_plug_activate;
    p->plugin.deactivate = my_plug_deactivate;
    p->plugin.start_processing = my_plug_start_processing;
    p->plugin.stop_processing = my_plug_stop_processing;
    p->plugin.reset = my_plug_reset;
    p->plugin.process = my_plug_process;
    p->plugin.get_extension = my_plug_get_extension;
    p->plugin.on_main_thread = my_plug_on_main_thread;
    
    // Set defaults
    p->param_freq = 0.5;
    p->param_shape = 0.0;
    p->param_width = 0.5;
    p->param_amp = 0.5;

    return &p->plugin;
}

//------------------------------------------------------------------------
// Factory
//------------------------------------------------------------------------
static struct {
    const clap_plugin_descriptor_t *desc;
    clap_plugin_t *(CLAP_ABI *create)(const clap_host_t *host);
} s_plugins[] = {
    {
        .desc = &s_my_plug_desc,
        .create = my_plug_create,
    },
};

static uint32_t plugin_factory_get_plugin_count(const struct clap_plugin_factory *factory) {
    return sizeof(s_plugins) / sizeof(s_plugins[0]);
}

static const clap_plugin_descriptor_t *plugin_factory_get_plugin_descriptor(const struct clap_plugin_factory *factory, uint32_t index) {
    return s_plugins[index].desc;
}

static const clap_plugin_t *plugin_factory_create_plugin(const struct clap_plugin_factory *factory, const clap_host_t *host, const char *plugin_id) {
    if (!clap_version_is_compatible(host->clap_version)) {
        return NULL;
    }
    const int N = sizeof(s_plugins) / sizeof(s_plugins[0]);
    for (int i = 0; i < N; ++i)
        if (!strcmp(plugin_id, s_plugins[i].desc->id))
            return s_plugins[i].create(host);
    return NULL;
}

static const clap_plugin_factory_t s_plugin_factory = {
    .get_plugin_count = plugin_factory_get_plugin_count,
    .get_plugin_descriptor = plugin_factory_get_plugin_descriptor,
    .create_plugin = plugin_factory_create_plugin,
};

//------------------------------------------------------------------------
// Entry Point
//------------------------------------------------------------------------
static bool entry_init(const char *plugin_path) {
    return true;
}
static void entry_deinit(void) {}

static const void *entry_get_factory(const char *factory_id) {
    if (!strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID))
        return &s_plugin_factory;
    return NULL;
}

CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    .clap_version = CLAP_VERSION_INIT,
    .init = entry_init,
    .deinit = entry_deinit,
    .get_factory = entry_get_factory,
};
