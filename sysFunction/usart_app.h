#ifndef __USART_APP_H__
#define __USART_APP_H__

#include "stdint.h"

#ifdef __cplusplus
extern "C" {
#endif

int my_printf(uint32_t usart_periph, const char *format, ...);
void uart_task(void);
void system_selftest(void); // 系统自检函数
int rtc_time_config(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second); // RTC时间配置函数
int parse_and_set_rtc_time(char* time_str); // 解析并设置RTC时间
void show_current_rtc_time(void); // 显示当前RTC时间
void read_config_file(void); // 读取配置文件
int parse_ini_value(char* line, const char* key, char* value, int value_size); // 解析INI键值对
int read_ratio_value(char* ratio_value, int value_size); // 读取Ratio Ch0值
int modify_ratio_value(const char* new_value); // 修改Ratio Ch0值
void enter_ratio_mode(void); // 进入变比模式
void process_ratio_input(char* input); // 处理变比值输入
int read_limit_value(char* limit_value, int value_size); // 读取Limit Ch0值
int modify_limit_value(const char* new_value); // 修改Limit Ch0值
void enter_limit_mode(void); // 进入报警阈值模式
void process_limit_input(char* input); // 处理报警阈值输入
int save_param_to_flash(const char* ratio_value, const char* limit_value); // 保存参数到Flash
int read_param_from_flash(char* ratio_value, char* limit_value, int value_size); // 从Flash读取参数
void config_save_mode(void); // 配置保存模式
void config_read_mode(void); // 配置读取模式
float get_adc_voltage(void); // 获取ADC电压值
void enter_periodic_sampling_mode(void); // 进入周期采样模式
void exit_periodic_sampling_mode(void); // 退出周期采样模式
void periodic_sampling_task(void); // 周期采样任务处理
void update_oled_display(void); // 更新OLED显示
void key1_task(void); // KEY1按键检测和处理
void key2_task(void); // KEY2按键检测和处理 (5S采样周期)
void key3_task(void); // KEY3按键检测和处理 (10S采样周期)
void key4_task(void); // KEY4按键检测和处理 (15S采样周期)
uint32_t rtc_to_unix_timestamp(void); // 将RTC时间转换为Unix时间戳
void unix_timestamp_to_rtc(uint32_t timestamp, int* year, int* month, int* day, int* hour, int* minute, int* second); // Unix时间戳解码
void test_timestamp_consistency(void); // 测试时间戳编码解码一致性
void test_voltage_encryption_consistency(void); // 测试电压加密解码一致性
uint32_t voltage_to_hex(float voltage); // 将电压值转换为4字节HEX格式
float hex_to_voltage(uint32_t hex_value); // 将4字节HEX格式转换为电压值
int save_sampling_period_to_flash(uint32_t period_ms); // 保存采样周期到Flash
uint32_t read_sampling_period_from_flash(void); // 从Flash读取采样周期
void init_sampling_period(void); // 初始化采样周期（从Flash读取）
int save_log_id_to_flash(uint32_t id); // 保存日志ID到Flash
uint32_t read_log_id_from_flash(void); // 从Flash读取日志ID
int save_rtc_time_to_flash(void); // 保存RTC时间到Flash
int read_rtc_time_from_flash(rtc_parameter_struct *rtc_time); // 从Flash读取RTC时间
int restore_rtc_time_from_flash(void); // 从Flash恢复RTC时间到RTC寄存器
void generate_datetime_string(char* datetime_str, int str_size); // 生成datetime格式字符串
void generate_log_datetime_string(char* datetime_str, int str_size); // 生成日志专用时间格式字符串
int ensure_tf_mounted(void); // 确保TF卡已挂载
int create_tf_folders(void); // 创建TF卡文件夹
void init_tf_storage(void); // 初始化TF卡存储系统
void write_log(const char* log_message); // 写入日志
void save_sample_data(float voltage, uint8_t over_limit, float limit_value); // 存储采样数据
void save_overlimit_data(float voltage, float limit_value); // 存储超限数据
void save_hidedata(float voltage, uint8_t over_limit); // 存储加密数据

// TF卡增强功能
int check_tf_write_protection(void); // 检查TF卡写保护状态
int tf_card_status_check(void); // TF卡状态检查
void set_absolute_path_mode(uint8_t enable); // 设置绝对路径模式
int create_absolute_path_folders(const char* base_path); // 创建绝对路径文件夹
int retry_tf_operation(int (*operation)(void), int max_retries); // TF卡操作重试机制

#ifdef __cplusplus
}
#endif

#endif
