#include <string.h>
#include "tapp_api.h"
#include "clap/clap.h"

extern const clap_plugin_entry_t clap_entry;

static const void *my_host_get_extension(const struct clap_host *host, const char *extension_id);
static void my_host_request_restart(const struct clap_host *host);
static void my_host_request_process(const struct clap_host *host);
static void my_host_request_callback(const struct clap_host *host);

#define MAX_PARAMS 100
#define MAX_NAME_LEN 32
#define MAX_DISPLAY_LEN 64

typedef struct {
    clap_id id;
    char name[MAX_NAME_LEN];
    char display_text[MAX_DISPLAY_LEN];
    double min;
    double max;
    double def;
    double value;
    clap_param_info_flags flags;
} my_param_t;

typedef struct {
    clap_host_t host;

    const clap_plugin_factory_t* factory;
    const clap_plugin_t* plugin;
    const clap_plugin_params_t* ext_params;

    bool active;
    bool btn1_pressed;
    bool btn2_pressed;
    bool btn3_pressed;
    
    my_param_t params[MAX_PARAMS];
    uint32_t param_count;
    uint32_t selected_param;
    uint32_t scroll_offset;
    
    // Audio Thread Communication
    struct {
        clap_id param_id;
        double value;
        volatile bool pending; 
    } audio_update;

    struct {
        uint8_t type; // 0=note_on, 1=note_off
        uint8_t note;
        uint8_t velocity;
    } midi_queue[32];

    volatile uint32_t midi_w;
    volatile uint32_t midi_r;

    struct {
        clap_id param_id;
        double value;
    } feedback_queue[32];
    volatile uint32_t fb_w;
    volatile uint32_t fb_r;
} my_model_t;

//----------------------------------------------------------------------
// CLAP Host Callbacks
//----------------------------------------------------------------------
static const void *my_host_get_extension(const struct clap_host *host, const char *extension_id) {
    return NULL;
}
static void my_host_request_restart(const struct clap_host *host) {}
static void my_host_request_process(const struct clap_host *host) {}
static void my_host_request_callback(const struct clap_host *host) {}

//----------------------------------------------------------------------
// Engine Callbacks
//----------------------------------------------------------------------

static void my_engine_init(os_core_t* core) {}

static uint32_t my_in_events_size(const clap_input_events_t *list);
static const clap_event_header_t *my_in_events_get(const clap_input_events_t *list, uint32_t index);
static bool my_out_events_try_push(const clap_output_events_t *list, const clap_event_header_t *event);


typedef struct {
    int count;
    clap_event_header_t** headers;
} my_in_events_ctx_t;

static uint32_t my_in_events_size(const clap_input_events_t *list) {
    my_in_events_ctx_t* data = (my_in_events_ctx_t*)list->ctx;
    return data->count;
}

static const clap_event_header_t *my_in_events_get(const clap_input_events_t *list, uint32_t index) {
    my_in_events_ctx_t* data = (my_in_events_ctx_t*)list->ctx;
    if ((int)index >= data->count) return NULL;
    return data->headers[index];
}

// Helper for Output Events
static bool my_out_events_try_push(const clap_output_events_t *list, const clap_event_header_t *event) {
    my_model_t* m = (my_model_t*)list->ctx;
    if (event->type == CLAP_EVENT_PARAM_VALUE) {
        const clap_event_param_value_t* pev = (const clap_event_param_value_t*)event;
        uint32_t w = m->fb_w;
        uint32_t next_w = (w + 1) % 32;
        if (next_w != m->fb_r) {
            m->feedback_queue[w].param_id = pev->param_id;
            m->feedback_queue[w].value = pev->value;
            m->fb_w = next_w;
        }
    }
    return true; 
}

// Redefine engine process with actual helpers
static void my_engine_process(engine_t* restrict engine, mixer_t* restrict mix) {
    my_model_t* m = (my_model_t*)engine;
    if (!m->plugin || !m->active) {
        // Zero output
        float* out = mixer_get_out(mix);
        memset(out, 0, mixer_get_fs(mix) * sizeof(float)); 
        return;
    }

    uint32_t total_samples = mixer_get_fs(mix);
    uint32_t nframes = total_samples / 2;

    float l_buf[nframes];
    float r_buf[nframes];
    memset(l_buf, 0, nframes * sizeof(float));
    memset(r_buf, 0, nframes * sizeof(float));

    float* in_ptrs[] = { l_buf, r_buf };
    float* out_ptrs[] = { l_buf, r_buf };

    clap_audio_buffer_t in_audio = {
        .data32 = in_ptrs,
        .data64 = NULL,
        .channel_count = 2,
        .latency = 0,
        .constant_mask = 0
    };
    
    clap_audio_buffer_t out_audio = {
        .data32 = out_ptrs,
        .data64 = NULL,
        .channel_count = 2,
        .latency = 0,
        .constant_mask = 0
    };

    clap_event_header_t* event_ptrs[64];
    clap_event_param_value_t param_ev;
    int ev_count = 0;

    if (m->audio_update.pending) {
        param_ev.header.size = sizeof(clap_event_param_value_t);
        param_ev.header.time = 0;
        param_ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        param_ev.header.type = CLAP_EVENT_PARAM_VALUE;
        param_ev.header.flags = 0;
        param_ev.param_id = m->audio_update.param_id;
        param_ev.cookie = NULL;
        param_ev.note_id = -1;
        param_ev.port_index = -1;
        param_ev.channel = -1;
        param_ev.key = -1;
        param_ev.value = m->audio_update.value;
        
        event_ptrs[ev_count++] = &param_ev.header;
        m->audio_update.pending = false;
    }

    // Process MIDI
    clap_event_note_t note_evs[32];
    while (m->midi_r != m->midi_w && ev_count < 32) {
        uint32_t r = m->midi_r;
        uint8_t type = m->midi_queue[r].type;
        uint8_t note = m->midi_queue[r].note;
        uint8_t vel = m->midi_queue[r].velocity;
        m->midi_r = (r + 1) % 32;

        note_evs[ev_count].header.size = sizeof(clap_event_note_t);
        note_evs[ev_count].header.time = 0;
        note_evs[ev_count].header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        note_evs[ev_count].header.type = (type == 0) ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
        note_evs[ev_count].header.flags = 0;
        note_evs[ev_count].note_id = -1;
        note_evs[ev_count].port_index = 0;
        note_evs[ev_count].channel = 0;
        note_evs[ev_count].key = note;
        note_evs[ev_count].velocity = (double)vel / 127.0;

        event_ptrs[ev_count] = &note_evs[ev_count].header;
        ev_count++;
    }



    my_in_events_ctx_t ev_ctx = { .count = ev_count, .headers = event_ptrs };

    clap_input_events_t in_events = {
        .ctx = &ev_ctx,
        .size = my_in_events_size,
        .get = my_in_events_get
    };

    clap_output_events_t out_events = {
        .ctx = m,
        .try_push = my_out_events_try_push
    };

    clap_process_t process = {
        .steady_time = 0,
        .frames_count = nframes,
        .transport = NULL,
        .audio_inputs = &in_audio,
        .audio_outputs = &out_audio,
        .audio_inputs_count = 1,
        .audio_outputs_count = 1,
        .in_events = &in_events,
        .out_events = &out_events
    };

    m->plugin->process(m->plugin, &process);

    // Interleave output
    float* out = mixer_get_out(mix);
    for (uint32_t i = 0; i < nframes; i++) {
        out[i*2] = l_buf[i];
        out[i*2+1] = r_buf[i];
    }
}


static void my_engine_defaults(engine_t* engine) {}
static void my_engine_cleanup(os_core_t* core) {}
static void my_engine_active(engine_t* engine, bool state) {}
static uint_fast8_t my_engine_is_active(engine_t* engine) { return 1; }
static void my_engine_sync(engine_t* engine) {}
static void my_engine_set_sync(engine_t* engine, bool state) {}
static bool my_engine_is_synced(engine_t* engine) { return false; }
static void my_engine_set_mode(engine_t* engine, uint_fast8_t mode) {}
static uint_fast8_t my_engine_get_mode(engine_t* engine) { return 0; }
static void my_engine_midi_cc(engine_t* engine, uint32_t channel, uint32_t control, uint32_t val) {}
static void my_engine_midi_note(engine_t* engine, uint32_t ch, bool state, uint32_t n, uint32_t vel) {
    my_model_t* m = (my_model_t*)engine;
    uint32_t w = m->midi_w;
    uint32_t next_w = (w + 1) % 32;
    if (next_w != m->midi_r) {
        m->midi_queue[w].type = state ? 0 : 1;
        m->midi_queue[w].note = n;
        m->midi_queue[w].velocity = vel;
        m->midi_w = next_w;
    }
}
static void my_engine_midi_pitch_bend(engine_t* engine, uint32_t channel, int32_t value) {}
static void my_engine_midi_aftertouch(engine_t* engine, uint32_t channel, uint32_t value) {}
static void my_engine_midi_prog_change(engine_t* engine, uint32_t channel, uint32_t program) {}
static void my_engine_midi_transport(engine_t* engine, uint8_t command) {}

static const engine_callbacks_t my_engine_callbacks = {
    .init = my_engine_init,
    .process = my_engine_process,
    .defaults = my_engine_defaults,
    .cleanup = my_engine_cleanup,
    .active = my_engine_active,
    .is_active = my_engine_is_active,
    .sync = my_engine_sync,
    .set_sync = my_engine_set_sync,
    .is_synced = my_engine_is_synced,
    .set_mode = my_engine_set_mode,
    .get_mode = my_engine_get_mode,
    .midi_cc = my_engine_midi_cc,
    .midi_note = my_engine_midi_note,
    .midi_pitch_bend = my_engine_midi_pitch_bend,
    .midi_aftertouch = my_engine_midi_aftertouch,
    .midi_prog_change = my_engine_midi_prog_change,
    .midi_transport = my_engine_midi_transport,
};

//----------------------------------------------------------------------
// App Model Init/Deinit
//----------------------------------------------------------------------
static bool my_init(os_app_t* app, va_list args) {
    my_model_t* m = os_app_get_model(app);
    if (!m) return false;
    
    memset(m, 0, sizeof(my_model_t));
    app->engine_ctx = m;

    clap_version_t v = CLAP_VERSION_INIT;
    m->host.clap_version = v;
    m->host.host_data = m;
    m->host.name = "TappHost";
    m->host.vendor = "Bedtime";
    m->host.url = "https://b.edti.me";
    m->host.version = "1.0.0";
    m->host.get_extension = my_host_get_extension;
    m->host.request_restart = my_host_request_restart;
    m->host.request_process = my_host_request_process;
    m->host.request_callback = my_host_request_callback;

    // Load Plugin
    if (!clap_entry.init(CLAP_PLUGIN_FACTORY_ID)) {
        // printf("Failed to init clap entry\n");
        return false;
    }
    
    m->factory = clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID);
    if (!m->factory) return false;
    
    m->plugin = m->factory->create_plugin(m->factory, &m->host, "com.bedtime.clap-signal-generator");
    if (!m->plugin) return false;
    
    if (!m->plugin->init(m->plugin)) return false;
    
    // Extensions
    m->ext_params = m->plugin->get_extension(m->plugin, CLAP_EXT_PARAMS);
    
    // Activation (Sample rate 48000, block size 128 - needs to match engine)
    // Tapp engine defaults 48k.
    if (!m->plugin->activate(m->plugin, 48000, 32, 4096)) return false;
    if (!m->plugin->start_processing(m->plugin)) return false;

    m->active = true;

    // Scan Params
    if (m->ext_params) {
        uint32_t total_count = m->ext_params->count(m->plugin);
        uint32_t stored_count = 0;
        
        for (uint32_t i = 0; i < total_count && stored_count < MAX_PARAMS; i++) {
            clap_param_info_t info;
            if (m->ext_params->get_info(m->plugin, i, &info)) {
                if (info.flags & CLAP_PARAM_IS_HIDDEN) continue;

                m->params[stored_count].id = info.id;
                strncpy(m->params[stored_count].name, info.name, MAX_NAME_LEN);
                m->params[stored_count].min = info.min_value;
                m->params[stored_count].max = info.max_value;
                m->params[stored_count].def = info.default_value;
                m->params[stored_count].flags = info.flags;
                
                double val = 0;
                m->ext_params->get_value(m->plugin, info.id, &val);
                m->params[stored_count].value = val;

                m->ext_params->value_to_text(m->plugin, info.id, val, m->params[stored_count].display_text, MAX_DISPLAY_LEN);
                
                stored_count++;
            }
        }
        m->param_count = stored_count;
    }

    return true;
}

static bool my_deinit(os_app_t* app) {
    return true;
}

//----------------------------------------------------------------------
// UI
//----------------------------------------------------------------------
static void draw_btn_status(gfx_t* gfx, int x, int y, int w, int h, const char* label, bool active) {
    gfx_set_color(gfx, 1);
    if (active) {
        gfx_draw_rect_fill_r(gfx, x, y, w, h, 2);
    } else {
        gfx_draw_rect_r(gfx, x, y, w, h, 2);
    }
    gfx_set_color(gfx, active ? 0 : 1);
    
    // Center text (Approximate for fixed width font)
    int text_w = strlen(label) * 8;
    int text_x = x + (w - text_w) / 2;
    int text_y = y + (h - 8) / 2;
    
    gfx_draw_str(gfx, text_x, text_y, label);
}

static void my_redraw(gfx_t* gfx, const os_app_t* app) {
    my_model_t* m = os_app_get_model(app);

    gfx_set_color(gfx, 0);
    gfx_draw_rect_fill(gfx, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    gfx_set_color(gfx, 1);

    // Status Buttons
    draw_btn_status(gfx, 10, 5, 75, 20, "Fine", m->btn1_pressed);
    draw_btn_status(gfx, 90, 5, 160, 20, "Reset", m->btn2_pressed && m->btn3_pressed);
    draw_btn_status(gfx, 255, 5, 65, 20, "<", false);
    draw_btn_status(gfx, 325, 5, 65, 20, ">", false);
    
    gfx_set_color(gfx, 1);
    gfx_draw_line(gfx, 10, 30, SCREEN_WIDTH-10, 30);
    int y = 40;
    int line_h = 20;

    uint32_t max_visible = (SCREEN_HEIGHT - 40) / line_h;
    
    if (m->selected_param < m->scroll_offset) {
        m->scroll_offset = m->selected_param;
    } else if (m->selected_param >= m->scroll_offset + max_visible) {
        m->scroll_offset = m->selected_param - max_visible + 1;
    }

    uint32_t end_idx = m->scroll_offset + max_visible;
    if (end_idx > m->param_count) end_idx = m->param_count;

    for (uint32_t i = m->scroll_offset; i < end_idx; i++) {
        const char* name = m->params[i].name;
        const char* val = m->params[i].display_text;
        
        if (i == m->selected_param) {
            gfx_set_color(gfx, 1);
            gfx_draw_rect_fill_r(gfx, 10, y-5, SCREEN_WIDTH-20, line_h, 2);
            gfx_set_color(gfx, 0);
            gfx_draw_str(gfx, 20, y, name);
            gfx_draw_str(gfx, 200, y, val);
        } else {
            gfx_set_color(gfx, 1);
            gfx_draw_str(gfx, 20, y, name);
            gfx_draw_str(gfx, 200, y, val);
        }
        y += line_h;
    }
    
    if (m->param_count > max_visible) {
        ui_draw_scrollbar(gfx, SCREEN_WIDTH - 8, 40, max_visible * line_h, m->selected_param, m->param_count);
    }
}

//----------------------------------------------------------------------
// Input
//----------------------------------------------------------------------
static bool my_tick(os_app_t* app) {
    my_model_t* m = os_app_get_model(app);
    int32_t diff = os_controls_encoder_get_delta();
    
    if (diff != 0 && m->param_count > 0 && m->ext_params) {
        my_param_t* p = &m->params[m->selected_param];
        
        if (!(p->flags & CLAP_PARAM_IS_READONLY)) {
            double range = p->max - p->min;
            double step;
            
            if (p->flags & CLAP_PARAM_IS_STEPPED) {
                step = 0.5;
            } else {
                step = range / 50.0;
                if (m->btn1_pressed) {
                    step = range / 1000.0;
                }
            }
            
            double new_val = p->value + diff * step;
            
            if (p->flags & CLAP_PARAM_IS_ENUM) {
                if (new_val < p->min) new_val = p->max;
                else if (new_val > p->max) new_val = p->min;
            } else if (p->flags & CLAP_PARAM_IS_PERIODIC) {
                if (new_val < p->min) new_val += range;
                else if (new_val > p->max) new_val -= range;
            } else {
                if (new_val < p->min) new_val = p->min;
                if (new_val > p->max) new_val = p->max;
            }
            
            if (new_val != p->value) {
                p->value = new_val;
                m->ext_params->value_to_text(m->plugin, p->id, new_val, p->display_text, MAX_DISPLAY_LEN);

                m->audio_update.param_id = p->id;
                m->audio_update.value = new_val;
                m->audio_update.pending = true;
            }
        }
    }

    // Check feedback queue
    while (m->fb_r != m->fb_w) {
        uint32_t r = m->fb_r;
        clap_id pid = m->feedback_queue[r].param_id;
        double val = m->feedback_queue[r].value;
        m->fb_r = (r + 1) % 32;

        for (uint32_t i = 0; i < m->param_count; i++) {
            if (m->params[i].id == pid) {
                m->params[i].value = val;
                m->ext_params->value_to_text(m->plugin, pid, val, m->params[i].display_text, MAX_DISPLAY_LEN);
                break;
            }
        }
    }

    return true;
}

static void my_input(os_app_t* app, uint8_t btn, KeyStateEnum state) {
    my_model_t* m = os_app_get_model(app);
    switch (btn) {
        case 0: 
            m->btn1_pressed = (state == KEY_STATE_PRESSED || state == KEY_STATE_HOLD); 
            break;
        case 1: 
            m->btn2_pressed = (state == KEY_STATE_PRESSED || state == KEY_STATE_HOLD); 
            break;
        case 2: 
            m->btn3_pressed = (state == KEY_STATE_PRESSED || state == KEY_STATE_HOLD); 
            break;
        default:
            break;
    }
    
    if (m->btn2_pressed && m->btn3_pressed && (state == KEY_STATE_PRESSED)) {
        if (m->param_count > 0 && m->ext_params) {
            my_param_t* p = &m->params[m->selected_param];
            if (p->value != p->def) {
                p->value = p->def;
                m->ext_params->value_to_text(m->plugin, p->id, p->value, p->display_text, MAX_DISPLAY_LEN);
                
                m->audio_update.param_id = p->id;
                m->audio_update.value = p->value;
                m->audio_update.pending = true;
            }
        }
    }

    if (state == KEY_STATE_PRESSED) {
        switch (btn) {
            case 3: // Up/Prev
                if (m->selected_param > 0) {
                    m->selected_param--;
                } else {
                    m->selected_param = m->param_count - 1;
                }
                break;
            case 4: // Down/Next
                if (m->selected_param < m->param_count - 1) {
                    m->selected_param++;
                } else {
                    m->selected_param = 0;
                }
                break;
        }

        uint32_t line_h = 20;
        uint32_t max_visible = (SCREEN_HEIGHT - 40) / line_h;
        
        if (m->selected_param < m->scroll_offset) {
            m->scroll_offset = m->selected_param;
        } else if (m->selected_param >= m->scroll_offset + max_visible) {
            if (m->selected_param == 0) {
                m->scroll_offset = 0;
            } else if (m->selected_param == m->param_count - 1) {
                m->scroll_offset = m->param_count - max_visible;
            }
            if ((int)m->scroll_offset < 0){
                m->scroll_offset = 0;
            } else {
                m->scroll_offset = m->selected_param - max_visible + 1;
            }
        }
    }

    if (m->scroll_offset > m->param_count) m->scroll_offset = 0;
}

static os_app_data_t my_data;

static os_app_t my_app = {
    .name = "Clap Host",
    .type = AppFullscreenType,
    .data = &my_data,
    .redraw = (os_app_redraw)my_redraw,
    .tick = my_tick,
    .on_input = my_input,
    .engine_cb = &my_engine_callbacks,
};

os_app_t* tapp_get_descriptor(void) {
    os_app_data_init(&my_data, sizeof(my_model_t), my_init, my_deinit);
    return &my_app;
}