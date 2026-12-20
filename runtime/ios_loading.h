#ifndef WZM_IOS_LOADING_H
#define WZM_IOS_LOADING_H
enum { IOS_STARTUP, IOS_LOBBY, IOS_LOADING_MAP, IOS_PLAYING };
enum { IOS_SHADER_IDLE, IOS_SHADER_READING, IOS_SHADER_REBUILD, IOS_SHADER_WARM };
int rt_ios_scene(void);
int rt_ios_content_stage(void);
int rt_ios_pad_connected(void);
int rt_ios_low_memory(void);
int rt_ios_startup_compat(void);
int rt_ios_shader_progress(long long *count);
#endif
