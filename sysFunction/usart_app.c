#include "mcu_cmic_gd32f470vet6.h"

__IO uint16_t tx_count = 0;
__IO uint8_t rx_flag = 0;
uint8_t uart_dma_buffer[512] = {0};

// RTC配置相关变量
static uint8_t rtc_config_mode = 0; // RTC配置模式标志
extern rtc_parameter_struct rtc_initpara;
extern uint32_t prescaler_a, prescaler_s;

// 配置文件相关变量
extern FATFS fs;
extern FIL fdst;

// ADC相关变量
extern uint16_t adc_value[1];

// 变比模式相关变量
static uint8_t ratio_config_mode = 0; // 变比配置模式标志
static char current_ratio_value[32] = {0}; // 当前变比值

// 报警阈值模式相关变量
static uint8_t limit_config_mode = 0; // 报警阈值配置模式标志
static char current_limit_value[32] = {0}; // 当前报警阈值

// Flash参数存储相关定义
#define FLASH_PARAM_SECTOR_ADDR 0x010000  // 使用64KB扇区地址存储参数
#define FLASH_RATIO_ADDR        0x010000  // Ratio值存储地址
#define FLASH_LIMIT_ADDR        0x010020  // Limit值存储地址
#define FLASH_PERIOD_ADDR       0x010040  // 采样周期存储地址
#define PARAM_MAX_SIZE          32        // 参数最大长度


// 周期采样模式相关变量
static uint8_t periodic_sampling_mode = 0; // 周期采样模式标志
static uint32_t sampling_timer = 0; // 采样计时器 (毫秒)
static uint32_t led_timer = 0; // LED闪烁计时器 (毫秒)
static uint8_t led_state = 0; // LED状态
static float current_adc_voltage = 0.0f; // 当前ADC电压值
static uint32_t sampling_period_ms = 5000; // 采样周期 (毫秒)，默认5秒

// 按键相关变量
static uint8_t key1_last_state = 1; // KEY1上次状态 (默认高电平)
static uint32_t key1_debounce_timer = 0; // KEY1消抖计时器
static uint8_t key1_pressed = 0; // KEY1按下标志
static uint8_t key2_last_state = 1; // KEY2上次状态 (默认高电平)
static uint32_t key2_debounce_timer = 0; // KEY2消抖计时器
static uint8_t key2_pressed = 0; // KEY2按下标志
static uint8_t key3_last_state = 1; // KEY3上次状态 (默认高电平)
static uint32_t key3_debounce_timer = 0; // KEY3消抖计时器
static uint8_t key3_pressed = 0; // KEY3按下标志
static uint8_t key4_last_state = 1; // KEY4上次状态 (默认高电平)
static uint32_t key4_debounce_timer = 0; // KEY4消抖计时器
static uint8_t key4_pressed = 0; // KEY4按下标志

// Hide模式相关变量
static uint8_t hide_mode = 0; // Hide模式标志，0=正常模式，1=Hide模式

// TF卡挂载状态
static uint8_t tf_mounted = 0; // TF卡挂载状态，0=未挂载，1=已挂载
static uint8_t tf_write_protected = 0; // TF卡写保护状态，0=无保护，1=写保护
static uint8_t absolute_path_mode = 0; // 绝对路径模式，0=相对路径，1=绝对路径
static char base_absolute_path[128] = "D:/TF_DATA"; // 绝对路径基础目录

// TF卡数据存储相关变量
static uint32_t sample_file_count = 0; // 当前采样文件中的数据条数
static uint32_t overlimit_file_count = 0; // 当前超限文件中的数据条数
static uint32_t hidedata_file_count = 0; // 当前加密文件中的数据条数
static uint32_t log_id = 0; // 日志文件ID（上电次数）
static char current_sample_filename[128] = {0}; // 当前采样文件名
static char current_overlimit_filename[128] = {0}; // 当前超限文件名
static char current_hidedata_filename[128] = {0}; // 当前加密文件名
static char current_log_filename[128] = {0}; // 当前日志文件名

// Flash存储日志ID的地址
#define FLASH_LOG_ID_ADDR       0x010060  // 日志ID存储地址
#define FLASH_RTC_TIME_ADDR     0x010080  // RTC时间存储地址
#define TF_RETRY_MAX_COUNT      3         // TF卡操作最大重试次数

// 检查TF卡写保护状态
int check_tf_write_protection(void)
{
    DSTATUS status = disk_status(0);
    if(status & STA_PROTECT) {
        tf_write_protected = 1;
        my_printf(DEBUG_USART, "TF card write protected\r\n");
        return 1;
    }
    tf_write_protected = 0;
    return 0;
}

// TF卡状态检查
int tf_card_status_check(void)
{
    DSTATUS status = disk_status(0);
    if(status & STA_NOINIT) {
        my_printf(DEBUG_USART, "TF card not initialized\r\n");
        return -1;
    }
    if(status & STA_PROTECT) {
        my_printf(DEBUG_USART, "TF card write protected\r\n");
        return -2;
    }
    return 0;
}

// 设置绝对路径模式
void set_absolute_path_mode(uint8_t enable)
{
    absolute_path_mode = enable;
    if(enable) {
        my_printf(DEBUG_USART, "Absolute path mode enabled: %s\r\n", base_absolute_path);
    } else {
        my_printf(DEBUG_USART, "Relative path mode enabled\r\n");
    }
}

// TF卡操作重试机制
int retry_tf_operation(int (*operation)(void), int max_retries)
{
    int result;
    int retry_count = 0;

    do {
        result = operation();
        if(result == 0) return 0; // 成功

        retry_count++;
        my_printf(DEBUG_USART, "TF operation retry %d/%d\r\n", retry_count, max_retries);

        // 重新初始化TF卡
        tf_mounted = 0;
        disk_initialize(0);

    } while(retry_count < max_retries);

    my_printf(DEBUG_USART, "TF operation failed after %d retries\r\n", max_retries);
    return -1;
}

// 确保TF卡已挂载
int ensure_tf_mounted(void)
{
    if(!tf_mounted) {
        // 检查TF卡状态
        if(tf_card_status_check() != 0) {
            return -1;
        }

        FRESULT result = f_mount(0, &fs);
        if(result == FR_OK) {
            tf_mounted = 1;
            check_tf_write_protection(); // 检查写保护状态
            return 0;
        } else if(result == FR_WRITE_PROTECTED) {
            my_printf(DEBUG_USART, "TF mount failed: write protected\r\n");
            tf_write_protected = 1;
            return -2;
        } else {
            my_printf(DEBUG_USART, "TF mount failed: %d\r\n", result);
            return -1;
        }
    }
    return 0; // 已经挂载
}

int my_printf(uint32_t usart_periph, const char *format, ...)
{
    char buffer[512];
    va_list arg;
    int len;
   
    va_start(arg, format);
    len = vsnprintf(buffer, sizeof(buffer), format, arg);
    va_end(arg);
    
    for(tx_count = 0; tx_count < len; tx_count++){
        usart_data_transmit(usart_periph, buffer[tx_count]);
        while(RESET == usart_flag_get(usart_periph, USART_FLAG_TBE));
    }
    
    return len;
}

// 十进制转BCD码
uint8_t dec_to_bcd(uint8_t dec)
{
    return ((dec / 10) << 4) | (dec % 10);
}

// BCD码转十进制
uint8_t bcd_to_dec(uint8_t bcd)
{
    return ((bcd >> 4) * 10) + (bcd & 0x0F);
}

// 计算星期几 (基于Zeller公式)
uint8_t calculate_day_of_week(uint16_t year, uint8_t month, uint8_t day)
{
    if (month < 3) {
        month += 12;
        year--;
    }
    uint8_t k = year % 100;
    uint8_t j = year / 100;
    uint8_t h = (day + ((13 * (month + 1)) / 5) + k + (k / 4) + (j / 4) - 2 * j) % 7;
    return (h == 0) ? RTC_SATURDAY : h; // 调整为RTC格式 (1=Monday, 7=Sunday)
}

// RTC时间配置函数
int rtc_time_config(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
{
    // 设置RTC参数
    rtc_initpara.factor_asyn = prescaler_a;
    rtc_initpara.factor_syn = prescaler_s;
    rtc_initpara.year = dec_to_bcd(year % 100); // 只取年份后两位
    rtc_initpara.month = month; // 月份直接使用
    rtc_initpara.date = dec_to_bcd(day);
    rtc_initpara.day_of_week = calculate_day_of_week(year, month, day);
    rtc_initpara.hour = dec_to_bcd(hour);
    rtc_initpara.minute = dec_to_bcd(minute);
    rtc_initpara.second = dec_to_bcd(second);
    rtc_initpara.display_format = RTC_24HOUR;
    rtc_initpara.am_pm = RTC_AM;

    // 初始化RTC
    if(ERROR == rtc_init(&rtc_initpara)) {
        return -1;
    }

    // 自动保存RTC时间到Flash
    save_rtc_time_to_flash();

    return 0;
}

// 解析时间字符串并配置RTC
int parse_and_set_rtc_time(char* time_str)
{
    uint16_t year;
    uint8_t month, day, hour, minute, second;

    // 解析时间字符串 "2025 01 01 12 00 30"
    int parsed = sscanf(time_str, "%hu %hhu %hhu %hhu %hhu %hhu",
                       &year, &month, &day, &hour, &minute, &second);

    if(parsed != 6) {
        my_printf(DEBUG_USART, "Time format error! Use: YYYY MM DD HH MM SS\r\n");
        return -1;
    }

    // 验证时间范围
    if(year < 2000 || year > 2099 || month < 1 || month > 12 ||
       day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59) {
        my_printf(DEBUG_USART, "Time value out of range!\r\n");
        return -1;
    }

    // 配置RTC时间
    if(rtc_time_config(year, month, day, hour, minute, second) == 0) {
        my_printf(DEBUG_USART, "RTC Config success\r\n");

        // 输出当前时间
        rtc_current_time_get(&rtc_initpara);
        my_printf(DEBUG_USART, "Time: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
                 bcd_to_dec(rtc_initpara.year),
                 rtc_initpara.month,
                 bcd_to_dec(rtc_initpara.date),
                 bcd_to_dec(rtc_initpara.hour),
                 bcd_to_dec(rtc_initpara.minute),
                 bcd_to_dec(rtc_initpara.second));
        return 0;
    } else {
        my_printf(DEBUG_USART, "RTC Config failed!\r\n");
        return -1;
    }
}

// 解析INI文件中的键值对
int parse_ini_value(char* line, const char* key, char* value, int value_size)
{
    char* pos = strstr(line, key);
    if(pos == NULL) return -1;

    pos += strlen(key);
    // 跳过空格
    while(*pos == ' ' || *pos == '\t') pos++;
    // 必须有等号
    if(*pos != '=') return -1;
    pos++; // 跳过等号
    // 跳过等号后的空格
    while(*pos == ' ' || *pos == '\t') pos++;

    // 复制值到输出缓冲区
    int i = 0;
    while(*pos && *pos != '\r' && *pos != '\n' && i < value_size - 1) {
        value[i++] = *pos++;
    }
    // 去除尾部空格
    while(i > 0 && (value[i-1] == ' ' || value[i-1] == '\t')) {
        i--;
    }
    value[i] = '\0';

    return 0;
}

// 读取配置文件
void read_config_file(void)
{
    FRESULT result;
    UINT br;
    char buffer[512];
    char ratio_ch0[32] = {0};
    char limit_ch0[32] = {0};
    int found_ratio = 0, found_limit = 0;
    int in_ratio_section = 0, in_limit_section = 0;

    // 尝试打开config.ini文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_OPEN_EXISTING | FA_READ);

    if(result != FR_OK) {
        my_printf(DEBUG_USART, "config.ini file not found\r\n");
        return;
    }

    // 读取文件内容
    result = f_read(&fdst, buffer, sizeof(buffer) - 1, &br);
    if(result != FR_OK || br == 0) {
        my_printf(DEBUG_USART, "config.ini file read error\r\n");
        f_close(&fdst);
        return;
    }

    buffer[br] = '\0'; // 确保字符串结束
    f_close(&fdst);

    // 逐行解析文件内容
    char* line = strtok(buffer, "\r\n");
    while(line != NULL) {
        // 去除行首空格
        while(*line == ' ' || *line == '\t') line++;

        // 跳过第一行的"config.ini"标题行
        if(strstr(line, "config.ini")) {
            line = strtok(NULL, "\r\n");
            continue;
        }

        // 检查是否是段标题
        if(strstr(line, "[Ratio]")) {
            in_ratio_section = 1;
            in_limit_section = 0;
        }
        else if(strstr(line, "[Limit]")) {
            in_ratio_section = 0;
            in_limit_section = 1;
        }
        // 在Ratio段中查找ch0
        else if(in_ratio_section && strstr(line, "Ch0")) {
            if(parse_ini_value(line, "Ch0", ratio_ch0, sizeof(ratio_ch0)) == 0) {
                found_ratio = 1;
            }
        }
        // 在Limit段中查找ch0
        else if(in_limit_section && strstr(line, "Ch0")) {
            if(parse_ini_value(line, "Ch0", limit_ch0, sizeof(limit_ch0)) == 0) {
                found_limit = 1;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    // 输出解析结果
    if(found_ratio) {
        my_printf(DEBUG_USART, "Ratio = %s\r\n", ratio_ch0);
    }
    if(found_limit) {
        my_printf(DEBUG_USART, "Limit = %s\r\n", limit_ch0);
    }

    my_printf(DEBUG_USART, "config read success\r\n");
}

// 读取Ratio Ch0值
int read_ratio_value(char* ratio_value, int value_size)
{
    FRESULT result;
    UINT br;
    char buffer[512];
    int found_ratio = 0;
    int in_ratio_section = 0;

    // 尝试打开config.ini文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_OPEN_EXISTING | FA_READ);
    if(result != FR_OK) {
        return -1; // 文件不存在
    }

    // 读取文件内容
    result = f_read(&fdst, buffer, sizeof(buffer) - 1, &br);
    if(result != FR_OK || br == 0) {
        f_close(&fdst);
        return -1; // 读取失败
    }

    buffer[br] = '\0';
    f_close(&fdst);

    // 逐行解析文件内容
    char* line = strtok(buffer, "\r\n");
    while(line != NULL) {
        while(*line == ' ' || *line == '\t') line++;

        if(strstr(line, "config.ini")) {
            line = strtok(NULL, "\r\n");
            continue;
        }

        if(strstr(line, "[Ratio]")) {
            in_ratio_section = 1;
        }
        else if(strstr(line, "[Limit]")) {
            in_ratio_section = 0;
        }
        else if(in_ratio_section && strstr(line, "Ch0")) {
            if(parse_ini_value(line, "Ch0", ratio_value, value_size) == 0) {
                found_ratio = 1;
                break;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    return found_ratio ? 0 : -1;
}

// 修改Ratio Ch0值
int modify_ratio_value(const char* new_value)
{
    FRESULT result;
    UINT br, bw;
    char buffer[512];
    char new_buffer[512];
    int in_ratio_section = 0;
    int modified = 0;
    int new_pos = 0;

    // 读取原文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_OPEN_EXISTING | FA_READ);
    if(result != FR_OK) {
        return -1;
    }

    result = f_read(&fdst, buffer, sizeof(buffer) - 1, &br);
    if(result != FR_OK || br == 0) {
        f_close(&fdst);
        return -1;
    }
    buffer[br] = '\0';
    f_close(&fdst);

    // 逐行处理并修改
    char* line = strtok(buffer, "\r\n");
    while(line != NULL) {
        while(*line == ' ' || *line == '\t') line++;

        if(strstr(line, "[Ratio]")) {
            in_ratio_section = 1;
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        else if(strstr(line, "[Limit]")) {
            in_ratio_section = 0;
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        else if(in_ratio_section && strstr(line, "Ch0")) {
            // 替换Ch0的值
            new_pos += sprintf(new_buffer + new_pos, "Ch0 = %s\r\n", new_value);
            modified = 1;
        }
        else {
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        line = strtok(NULL, "\r\n");
    }

    if(!modified) {
        return -1; // 没有找到要修改的项
    }

    // 写回文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_CREATE_ALWAYS | FA_WRITE);
    if(result != FR_OK) {
        return -1;
    }

    result = f_write(&fdst, new_buffer, new_pos, &bw);
    f_close(&fdst);

    return (result == FR_OK && bw == new_pos) ? 0 : -1;
}

// 进入变比模式
void enter_ratio_mode(void)
{
    // 读取当前Ratio值
    if(read_ratio_value(current_ratio_value, sizeof(current_ratio_value)) == 0) {
        my_printf(DEBUG_USART, "Ratio = %s\r\n", current_ratio_value);
        my_printf(DEBUG_USART, "Input value(0-100):\r\n");
        ratio_config_mode = 1;
    } else {
        my_printf(DEBUG_USART, "config.ini file not found\r\n");
    }
}

// 处理变比值输入
void process_ratio_input(char* input)
{
    float value = atof(input);

    // 验证范围 0-100
    if(value >= 0.0 && value <= 100.0) {
        // 修改配置文件
        if(modify_ratio_value(input) == 0) {
            strcpy(current_ratio_value, input); // 更新当前值
            my_printf(DEBUG_USART, "ratio modified success\r\n");
            my_printf(DEBUG_USART, "Ratio = %s\r\n", current_ratio_value);
        } else {
            my_printf(DEBUG_USART, "ratio modify failed\r\n");
            my_printf(DEBUG_USART, "Ratio = %s\r\n", current_ratio_value);
        }
    } else {
        my_printf(DEBUG_USART, "ratio invalid\r\n");
        my_printf(DEBUG_USART, "Ratio = %s\r\n", current_ratio_value);
    }

    ratio_config_mode = 0; // 退出变比配置模式
}

// 读取Limit Ch0值
int read_limit_value(char* limit_value, int value_size)
{
    FRESULT result;
    UINT br;
    char buffer[512];
    int found_limit = 0;
    int in_limit_section = 0;

    // 尝试打开config.ini文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_OPEN_EXISTING | FA_READ);
    if(result != FR_OK) {
        return -1; // 文件不存在
    }

    // 读取文件内容
    result = f_read(&fdst, buffer, sizeof(buffer) - 1, &br);
    if(result != FR_OK || br == 0) {
        f_close(&fdst);
        return -1; // 读取失败
    }

    buffer[br] = '\0';
    f_close(&fdst);

    // 逐行解析文件内容
    char* line = strtok(buffer, "\r\n");
    while(line != NULL) {
        while(*line == ' ' || *line == '\t') line++;

        if(strstr(line, "config.ini")) {
            line = strtok(NULL, "\r\n");
            continue;
        }

        if(strstr(line, "[Limit]")) {
            in_limit_section = 1;
        }
        else if(strstr(line, "[Ratio]")) {
            in_limit_section = 0;
        }
        else if(in_limit_section && strstr(line, "Ch0")) {
            if(parse_ini_value(line, "Ch0", limit_value, value_size) == 0) {
                found_limit = 1;
                break;
            }
        }
        line = strtok(NULL, "\r\n");
    }

    return found_limit ? 0 : -1;
}

// 修改Limit Ch0值
int modify_limit_value(const char* new_value)
{
    FRESULT result;
    UINT br, bw;
    char buffer[512];
    char new_buffer[512];
    int in_limit_section = 0;
    int modified = 0;
    int new_pos = 0;

    // 读取原文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_OPEN_EXISTING | FA_READ);
    if(result != FR_OK) {
        return -1;
    }

    result = f_read(&fdst, buffer, sizeof(buffer) - 1, &br);
    if(result != FR_OK || br == 0) {
        f_close(&fdst);
        return -1;
    }
    buffer[br] = '\0';
    f_close(&fdst);

    // 逐行处理并修改
    char* line = strtok(buffer, "\r\n");
    while(line != NULL) {
        while(*line == ' ' || *line == '\t') line++;

        if(strstr(line, "[Limit]")) {
            in_limit_section = 1;
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        else if(strstr(line, "[Ratio]")) {
            in_limit_section = 0;
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        else if(in_limit_section && strstr(line, "Ch0")) {
            // 替换Ch0的值
            new_pos += sprintf(new_buffer + new_pos, "Ch0 = %s\r\n", new_value);
            modified = 1;
        }
        else {
            new_pos += sprintf(new_buffer + new_pos, "%s\r\n", line);
        }
        line = strtok(NULL, "\r\n");
    }

    if(!modified) {
        return -1; // 没有找到要修改的项
    }

    // 写回文件
    ensure_tf_mounted();
    result = f_open(&fdst, "0:/config.ini", FA_CREATE_ALWAYS | FA_WRITE);
    if(result != FR_OK) {
        return -1;
    }

    result = f_write(&fdst, new_buffer, new_pos, &bw);
    f_close(&fdst);

    return (result == FR_OK && bw == new_pos) ? 0 : -1;
}

// 进入报警阈值模式
void enter_limit_mode(void)
{
    // 读取当前Limit值
    if(read_limit_value(current_limit_value, sizeof(current_limit_value)) == 0) {
        my_printf(DEBUG_USART, "limit = %s\r\n", current_limit_value);
        my_printf(DEBUG_USART, "Input value(0-200):\r\n");
        limit_config_mode = 1;
    } else {
        my_printf(DEBUG_USART, "config.ini file not found\r\n");
    }
}

// 处理报警阈值输入
void process_limit_input(char* input)
{
    float value = atof(input);

    // 验证范围 0-500
    if(value >= 0.0 && value <= 200.0) {
        // 修改配置文件
        if(modify_limit_value(input) == 0) {
            strcpy(current_limit_value, input); // 更新当前值
            my_printf(DEBUG_USART, "limit modified success\r\n");
            my_printf(DEBUG_USART, "limit = %s\r\n", current_limit_value);
        } else {
            my_printf(DEBUG_USART, "limit modify failed\r\n");
            my_printf(DEBUG_USART, "limit = %s\r\n", current_limit_value);
        }
    } else {
        my_printf(DEBUG_USART, "limit invalid\r\n");
        my_printf(DEBUG_USART, "limit = %s\r\n", current_limit_value);
    }
    limit_config_mode = 0; // 退出报警阈值配置模式
}

// 获取ADC电压值
float get_adc_voltage(void)
{
    // ADC参考电压3.3V，12位分辨率(4096)
    return (float)adc_value[0] * 3.3f / 4096.0f;
}

// 将RTC时间转换为Unix时间戳
uint32_t rtc_to_unix_timestamp(void)
{
    // 获取当前RTC时间
    rtc_current_time_get(&rtc_initpara);

    // 转换为实际数值
    int year = 2000 + bcd_to_dec(rtc_initpara.year);
    int month = rtc_initpara.month;
    int day = bcd_to_dec(rtc_initpara.date);
    int hour = bcd_to_dec(rtc_initpara.hour);
    int minute = bcd_to_dec(rtc_initpara.minute);
    int second = bcd_to_dec(rtc_initpara.second);

    // Unix时间戳计算（RTC本地时间转换为UTC时间）
    // 包含完整的闰年处理和标准Unix时间戳转换，减去8小时时差
    uint32_t days_since_2000 = 0;

    // 计算年份贡献的天数
    for(int y = 2000; y < year; y++) {
        if((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0)) {
            days_since_2000 += 366; // 闰年
        } else {
            days_since_2000 += 365; // 平年
        }
    }

    // 每月天数（平年）
    int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    // 判断当前年是否为闰年
    if((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) {
        days_in_month[1] = 29; // 闰年2月有29天
    }

    // 计算月份贡献的天数
    for(int m = 1; m < month; m++) {
        days_since_2000 += days_in_month[m - 1];
    }

    // 加上当前月的天数
    days_since_2000 += (day - 1);

    // 转换为秒数（先计算从2000年1月1日开始的秒数）
    uint32_t timestamp = days_since_2000 * 24 * 3600 + hour * 3600 + minute * 60 + second;

    // 加上2000年1月1日到1970年1月1日的秒数差值（946684800秒），得到标准Unix时间戳
    timestamp += 946684800;

    // 减去8小时（28800秒）转换为UTC时间
    timestamp -= 28800;

    return timestamp;
}

// Unix时间戳解码函数（用于验证时间戳正确性）
void unix_timestamp_to_rtc(uint32_t timestamp, int* year, int* month, int* day, int* hour, int* minute, int* second)
{
    // 加上8小时（28800秒）还原本地时间
    timestamp += 28800;

    // 减去1970年到2000年的偏移量
    timestamp -= 946684800;

    // 计算天数
    uint32_t days = timestamp / 86400;
    uint32_t remaining_seconds = timestamp % 86400;

    // 计算时分秒
    *hour = remaining_seconds / 3600;
    *minute = (remaining_seconds % 3600) / 60;
    *second = remaining_seconds % 60;

    // 计算年月日（从2000年开始）
    *year = 2000;
    while(days > 0) {
        int days_in_year = 365;
        if((*year % 4 == 0 && *year % 100 != 0) || (*year % 400 == 0)) {
            days_in_year = 366; // 闰年
        }

        if(days >= days_in_year) {
            days -= days_in_year;
            (*year)++;
        } else {
            break;
        }
    }

    // 计算月份和日期
    int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if((*year % 4 == 0 && *year % 100 != 0) || (*year % 400 == 0)) {
        days_in_month[1] = 29; // 闰年2月有29天
    }

    *month = 1;
    while(days > 0 && *month <= 12) {
        if(days >= days_in_month[*month - 1]) {
            days -= days_in_month[*month - 1];
            (*month)++;
        } else {
            break;
        }
    }

    *day = days + 1;
}

// 测试时间戳编码解码的一致性
void test_timestamp_consistency(void)
{
    // 获取当前RTC时间
    rtc_current_time_get(&rtc_initpara);

    // 原始时间
    int orig_year = 2000 + bcd_to_dec(rtc_initpara.year);
    int orig_month = rtc_initpara.month;
    int orig_day = bcd_to_dec(rtc_initpara.date);
    int orig_hour = bcd_to_dec(rtc_initpara.hour);
    int orig_minute = bcd_to_dec(rtc_initpara.minute);
    int orig_second = bcd_to_dec(rtc_initpara.second);

    // 编码为Unix时间戳
    uint32_t timestamp = rtc_to_unix_timestamp();

    // 解码回时间
    int decoded_year, decoded_month, decoded_day;
    int decoded_hour, decoded_minute, decoded_second;
    unix_timestamp_to_rtc(timestamp, &decoded_year, &decoded_month, &decoded_day,
                         &decoded_hour, &decoded_minute, &decoded_second);

    // 输出对比结果
    my_printf(DEBUG_USART, "Timestamp Test:\r\n");
    my_printf(DEBUG_USART, "Original: %04d-%02d-%02d %02d:%02d:%02d\r\n",
             orig_year, orig_month, orig_day, orig_hour, orig_minute, orig_second);
    my_printf(DEBUG_USART, "Unix TS:  0x%08lX (%lu)\r\n", timestamp, timestamp);
    my_printf(DEBUG_USART, "Decoded:  %04d-%02d-%02d %02d:%02d:%02d\r\n",
             decoded_year, decoded_month, decoded_day, decoded_hour, decoded_minute, decoded_second);

    // 检查是否一致
    if(orig_year == decoded_year && orig_month == decoded_month && orig_day == decoded_day &&
       orig_hour == decoded_hour && orig_minute == decoded_minute && orig_second == decoded_second) {
        my_printf(DEBUG_USART, "Timestamp consistency: PASS\r\n");
    } else {
        my_printf(DEBUG_USART, "Timestamp consistency: FAIL\r\n");
    }
}

// 测试电压加密解码的一致性（小数点后两位精度）
void test_voltage_encryption_consistency(void)
{
    // 测试用例：不同精度的电压值
    float test_voltages[] = {0.00f, 0.01f, 0.99f, 1.23f, 17.33f, 29.99f, 100.00f, 255.99f};
    int test_count = sizeof(test_voltages) / sizeof(test_voltages[0]);

    my_printf(DEBUG_USART, "Voltage Encryption Test:\r\n");

    uint8_t all_pass = 1;
    for(int i = 0; i < test_count; i++) {
        float original = test_voltages[i];

        // 加密
        uint32_t hex_value = voltage_to_hex(original);

        // 解码
        float decoded = hex_to_voltage(hex_value);

        // 计算误差（应该在0.01V以内）
        float error = (original > decoded) ? (original - decoded) : (decoded - original);
        uint8_t pass = (error <= 0.01f) ? 1 : 0;

        my_printf(DEBUG_USART, "%.2fV -> 0x%08lX -> %.2fV (error=%.3f) %s\r\n",
                 original, hex_value, decoded, error, pass ? "PASS" : "FAIL");

        if(!pass) all_pass = 0;
    }

    my_printf(DEBUG_USART, "Voltage encryption consistency: %s\r\n", all_pass ? "PASS" : "FAIL");
}

// 将电压值转换为4字节HEX格式（整数部分2字节+小数部分2字节，高位在前）
uint32_t voltage_to_hex(float voltage)
{
    // 分离整数部分和小数部分
    uint16_t integer_part = (uint16_t)voltage;

    // 保留小数后两位，然后乘以65536
    float decimal_fraction = voltage - integer_part;
    uint8_t decimal_two_digits = (uint8_t)(decimal_fraction * 100 + 0.5f); // 取小数后两位 (0-99)，四舍五入
    uint16_t decimal_part = decimal_two_digits * 65536 / 100; // 将两位小数转换为65536范围内的值

    // 组合为32位数值：高16位为整数部分，低16位为小数部分（高位在前）
    uint32_t hex_value = ((uint32_t)integer_part << 16) | decimal_part;

    return hex_value;
}

// 将4字节HEX格式转换为电压值（解码函数）
float hex_to_voltage(uint32_t hex_value)
{
    // 分离整数部分和小数部分
    uint16_t integer_part = (uint16_t)(hex_value >> 16);
    uint16_t decimal_part = (uint16_t)(hex_value & 0xFFFF);

    // 将小数部分转换回两位小数
    uint8_t decimal_two_digits = (uint8_t)(decimal_part * 100 / 65536);
    float decimal_fraction = (float)decimal_two_digits / 100.0f;

    // 组合为浮点数
    float voltage = (float)integer_part + decimal_fraction;

    return voltage;
}

// 保存采样周期到Flash
int save_sampling_period_to_flash(uint32_t period_ms)
{
    uint8_t period_buffer[4];

    // 将32位周期值转换为字节数组（小端序）
    period_buffer[0] = (period_ms >> 0) & 0xFF;
    period_buffer[1] = (period_ms >> 8) & 0xFF;
    period_buffer[2] = (period_ms >> 16) & 0xFF;
    period_buffer[3] = (period_ms >> 24) & 0xFF;

    // 写入Flash
    spi_flash_buffer_write(period_buffer, FLASH_PERIOD_ADDR, 4);
    spi_flash_wait_for_write_end();

    return 0;
}

// 从Flash读取采样周期
uint32_t read_sampling_period_from_flash(void)
{
    uint8_t period_buffer[4];
    uint32_t period_ms;

    // 从Flash读取4字节数据
    spi_flash_buffer_read(period_buffer, FLASH_PERIOD_ADDR, 4);

    // 转换为32位数值（小端序）
    period_ms = ((uint32_t)period_buffer[3] << 24) |
                ((uint32_t)period_buffer[2] << 16) |
                ((uint32_t)period_buffer[1] << 8) |
                ((uint32_t)period_buffer[0] << 0);

    // 验证读取的数据是否有效（5000, 10000, 15000毫秒）
    if(period_ms == 5000 || period_ms == 10000 || period_ms == 15000) {
        return period_ms;
    } else {
        return 5000; // 默认返回5秒
    }
}

// 初始化采样周期（从Flash读取）
void init_sampling_period(void)
{
    // 从Flash读取采样周期
    sampling_period_ms = read_sampling_period_from_flash();
}

// 保存日志ID到Flash
int save_log_id_to_flash(uint32_t id)
{
    uint8_t id_buffer[4];

    // 将32位ID值转换为字节数组（小端序）
    id_buffer[0] = (id >> 0) & 0xFF;
    id_buffer[1] = (id >> 8) & 0xFF;
    id_buffer[2] = (id >> 16) & 0xFF;
    id_buffer[3] = (id >> 24) & 0xFF;

    // 写入Flash
    spi_flash_buffer_write(id_buffer, FLASH_LOG_ID_ADDR, 4);
    spi_flash_wait_for_write_end();

    return 0;
}

// 从Flash读取日志ID
uint32_t read_log_id_from_flash(void)
{
    uint8_t id_buffer[4];
    uint32_t id;

    // 从Flash读取4字节数据
    spi_flash_buffer_read(id_buffer, FLASH_LOG_ID_ADDR, 4);

    // 转换为32位数值（小端序）
    id = ((uint32_t)id_buffer[3] << 24) |
         ((uint32_t)id_buffer[2] << 16) |
         ((uint32_t)id_buffer[1] << 8) |
         ((uint32_t)id_buffer[0] << 0);

    // 验证读取的数据是否有效（0-9999范围内）
    if(id <= 9999) {
        return id;
    } else {
        return 0; // 默认返回0
    }
}

// 保存RTC时间到Flash
int save_rtc_time_to_flash(void)
{
    uint8_t rtc_buffer[7]; // 存储年月日时分秒和星期

    // 获取当前RTC时间
    rtc_current_time_get(&rtc_initpara);

    // 将RTC时间数据打包到缓冲区
    rtc_buffer[0] = rtc_initpara.year;    // 年份(BCD格式)
    rtc_buffer[1] = rtc_initpara.month;   // 月份
    rtc_buffer[2] = rtc_initpara.date;    // 日期(BCD格式)
    rtc_buffer[3] = rtc_initpara.hour;    // 小时(BCD格式)
    rtc_buffer[4] = rtc_initpara.minute;  // 分钟(BCD格式)
    rtc_buffer[5] = rtc_initpara.second;  // 秒钟(BCD格式)
    rtc_buffer[6] = rtc_initpara.day_of_week; // 星期

    // 写入Flash
    spi_flash_buffer_write(rtc_buffer, FLASH_RTC_TIME_ADDR, 7);
    spi_flash_wait_for_write_end();

    return 0;
}

// 从Flash读取RTC时间
int read_rtc_time_from_flash(rtc_parameter_struct *rtc_time)
{
    uint8_t rtc_buffer[7];

    // 从Flash读取7字节RTC数据
    spi_flash_buffer_read(rtc_buffer, FLASH_RTC_TIME_ADDR, 7);

    // 检查数据有效性(避免全0xFF或全0x00的无效数据)
    if((rtc_buffer[0] == 0xFF && rtc_buffer[1] == 0xFF) ||
       (rtc_buffer[0] == 0x00 && rtc_buffer[1] == 0x00)) {
        return -1; // 数据无效
    }

    // 解包RTC时间数据
    rtc_time->year = rtc_buffer[0];
    rtc_time->month = rtc_buffer[1];
    rtc_time->date = rtc_buffer[2];
    rtc_time->hour = rtc_buffer[3];
    rtc_time->minute = rtc_buffer[4];
    rtc_time->second = rtc_buffer[5];
    rtc_time->day_of_week = rtc_buffer[6];

    return 0;
}

// 从Flash恢复RTC时间到RTC寄存器
int restore_rtc_time_from_flash(void)
{
    rtc_parameter_struct flash_rtc_time;

    // 从Flash读取RTC时间
    if(read_rtc_time_from_flash(&flash_rtc_time) == 0) {
        // 设置RTC预分频器
        flash_rtc_time.factor_asyn = prescaler_a;
        flash_rtc_time.factor_syn = prescaler_s;
        flash_rtc_time.display_format = RTC_24HOUR;
        flash_rtc_time.am_pm = RTC_AM;

        // 恢复RTC时间到寄存器
        if(rtc_init(&flash_rtc_time) == SUCCESS) {
            my_printf(DEBUG_USART, "RTC time restored from flash: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
                     bcd_to_dec(flash_rtc_time.year),
                     flash_rtc_time.month,
                     bcd_to_dec(flash_rtc_time.date),
                     bcd_to_dec(flash_rtc_time.hour),
                     bcd_to_dec(flash_rtc_time.minute),
                     bcd_to_dec(flash_rtc_time.second));
            return 0;
        } else {
            my_printf(DEBUG_USART, "Failed to restore RTC time from flash\r\n");
            return -1;
        }
    } else {
        my_printf(DEBUG_USART, "No valid RTC time found in flash\r\n");
        return -1;
    }
}

// 生成datetime格式的字符串（YYYYMMDDHHMMSS）
void generate_datetime_string(char* datetime_str, int str_size)
{
    rtc_current_time_get(&rtc_initpara);

    snprintf(datetime_str, str_size, "20%02d%02d%02d%02d%02d%02d",
             bcd_to_dec(rtc_initpara.year),
             rtc_initpara.month,
             bcd_to_dec(rtc_initpara.date),
             bcd_to_dec(rtc_initpara.hour),
             bcd_to_dec(rtc_initpara.minute),
             bcd_to_dec(rtc_initpara.second));
}

// 生成日志专用时间格式字符串（YYYY-MM-DD HH:MM:SS）
void generate_log_datetime_string(char* datetime_str, int str_size)
{
    rtc_current_time_get(&rtc_initpara);

    snprintf(datetime_str, str_size, "20%02d-%02d-%02d %02d:%02d:%02d",
             bcd_to_dec(rtc_initpara.year),
             rtc_initpara.month,
             bcd_to_dec(rtc_initpara.date),
             bcd_to_dec(rtc_initpara.hour),
             bcd_to_dec(rtc_initpara.minute),
             bcd_to_dec(rtc_initpara.second));
}

// 创建绝对路径文件夹
int create_absolute_path_folders(const char* base_path)
{
    FRESULT result;
    char folder_path[256];

    // 创建基础目录
    result = f_mkdir(base_path);


    // 创建sample文件夹
    snprintf(folder_path, sizeof(folder_path), "%s/sample", base_path);
    result = f_mkdir(folder_path);

    // 创建overLimit文件夹
    snprintf(folder_path, sizeof(folder_path), "%s/overLimit", base_path);
    result = f_mkdir(folder_path);


    // 创建log文件夹
    snprintf(folder_path, sizeof(folder_path), "%s/log", base_path);
    result = f_mkdir(folder_path);


    // 创建hideData文件夹
    snprintf(folder_path, sizeof(folder_path), "%s/hideData", base_path);
    result = f_mkdir(folder_path);


    return 0;
}

// 创建TF卡文件夹
int create_tf_folders(void)
{
    FRESULT result;

    // 确保TF卡已挂载
    int mount_result = ensure_tf_mounted();
    if(mount_result != 0) {
        if(mount_result == -2) {
            my_printf(DEBUG_USART, "TF mount error: write protected\r\n");
        } else {
            my_printf(DEBUG_USART, "TF mount error\r\n");
        }
        return -1;
    }

    // 检查写保护状态
    if(tf_write_protected) {
        my_printf(DEBUG_USART, "Cannot create folders: TF card write protected\r\n");
        return -2;
    }

    // 根据路径模式创建文件夹
    if(absolute_path_mode) {
        return create_absolute_path_folders(base_absolute_path);
    } else {
        // 创建sample文件夹
        result = f_mkdir("0:/sample");

        result = f_mkdir("0:/overLimit");

        result = f_mkdir("0:/log");

        result = f_mkdir("0:/hideData");

    }

    return 0;
}

// 初始化TF卡存储系统
void init_tf_storage(void)
{
    // 检查TF卡状态
    int status_check = tf_card_status_check();
    if(status_check != 0) {
        if(status_check == -2) {
            my_printf(DEBUG_USART, "TF card write protected, switching to read-only mode\r\n");
        } else {
            my_printf(DEBUG_USART, "TF card not available\r\n");
            return;
        }
    }

    // 创建必要的文件夹
    int folder_result = create_tf_folders();
    if(folder_result == 0) {

        // 从Flash读取日志ID并递增
        log_id = read_log_id_from_flash();
        log_id++; // 每次上电递增
        save_log_id_to_flash(log_id); // 保存新的ID

        // 生成日志文件名
        if(absolute_path_mode) {
            snprintf(current_log_filename, sizeof(current_log_filename),
                    "%s/log/log%lu.txt", base_absolute_path, log_id - 1);
        } else {
            snprintf(current_log_filename, sizeof(current_log_filename),
                    "0:/log/log%lu.txt", log_id - 1);
        }

        // 创建日志文件并写入启动信息（仅在非写保护状态下）
        if(!tf_write_protected) {
            FRESULT result;
            result = f_open(&fdst, current_log_filename, FA_CREATE_ALWAYS | FA_WRITE);
            if(result == FR_OK) {
                char datetime_str[24]; // 增加缓冲区大小以容纳新格式
                generate_log_datetime_string(datetime_str, sizeof(datetime_str)); // 使用新的日志时间格式

                UINT bw;
                char log_entry[128];
                snprintf(log_entry, sizeof(log_entry), "%s system init\r\n", datetime_str); // 调整为图片中的格式
                f_write(&fdst, log_entry, strlen(log_entry), &bw);
                f_close(&fdst);

            } else if(result == FR_WRITE_PROTECTED) {
                tf_write_protected = 1;
            }
        } else {
            my_printf(DEBUG_USART, "Log file creation skipped: write protected\r\n");
        }
    } 
    else if(folder_result == -2) {
        my_printf(DEBUG_USART, "TF card folder creation failed: write protected\r\n");
    } 
    else {
        my_printf(DEBUG_USART, "TF card folder creation failed\r\n");
    }

    // 重置文件计数器
    sample_file_count = 0;
    overlimit_file_count = 0;
    hidedata_file_count = 0;
}

// 写入日志
void write_log(const char* log_message)
{
    FRESULT result;
    UINT bw;
    char datetime_str[24]; // 增加缓冲区大小以容纳新格式
    char log_entry[256];

    // 检查写保护状态
    if(tf_write_protected) {
        my_printf(DEBUG_USART, "Log write skipped: TF card write protected\r\n");
        return;
    }

    generate_log_datetime_string(datetime_str, sizeof(datetime_str)); // 使用新的日志时间格式
    snprintf(log_entry, sizeof(log_entry), "%s %s\r\n", datetime_str, log_message);

    result = f_open(&fdst, current_log_filename, FA_OPEN_ALWAYS | FA_WRITE);
    if(result == FR_OK) {
        f_lseek(&fdst, f_size(&fdst)); // 移动到文件末尾
        f_write(&fdst, log_entry, strlen(log_entry), &bw);
        f_close(&fdst);
    }

}

// 存储采样数据到sample文件夹
void save_sample_data(float voltage, uint8_t over_limit, float limit_value)
{
    FRESULT result;
    UINT bw;
    char data_entry[128];

    // 如果是hide模式，不存储到sample文件夹
    if(hide_mode) {
        return;
    }

    // 检查是否需要创建新文件
    if(sample_file_count == 0 || sample_file_count >= 10) {
        char datetime_str[16];
        generate_datetime_string(datetime_str, sizeof(datetime_str));
        if(absolute_path_mode) {
            snprintf(current_sample_filename, sizeof(current_sample_filename),
                    "%s/sample/sampleData%s.txt", base_absolute_path, datetime_str);
        } else {
            snprintf(current_sample_filename, sizeof(current_sample_filename),
                    "0:/sample/sampleData%s.txt", datetime_str);
        }
        sample_file_count = 0;
    }

    // 格式化数据条目 - 新格式：YYYY-MM-DD HH:MM:SS 电压值V
    rtc_current_time_get(&rtc_initpara);
    snprintf(data_entry, sizeof(data_entry),
            "20%02d-%02d-%02d %02d:%02d:%02d %.1fV\r\n",
            bcd_to_dec(rtc_initpara.year),
            rtc_initpara.month,
            bcd_to_dec(rtc_initpara.date),
            bcd_to_dec(rtc_initpara.hour),
            bcd_to_dec(rtc_initpara.minute),
            bcd_to_dec(rtc_initpara.second),
            voltage);

    result = f_open(&fdst, current_sample_filename, FA_OPEN_ALWAYS | FA_WRITE);
    if(result == FR_OK) {
        f_lseek(&fdst, f_size(&fdst)); // 移动到文件末尾
        f_write(&fdst, data_entry, strlen(data_entry), &bw);
        f_close(&fdst);
        sample_file_count++;
    } 
}

// 存储超限数据到overLimit文件夹
void save_overlimit_data(float voltage, float limit_value)
{
    FRESULT result;
    UINT bw;
    char data_entry[128];


    // 检查是否需要创建新文件
    if(overlimit_file_count == 0 || overlimit_file_count >= 10) {
        char datetime_str[16];
        generate_datetime_string(datetime_str, sizeof(datetime_str));
        if(absolute_path_mode) {
            snprintf(current_overlimit_filename, sizeof(current_overlimit_filename),
                    "%s/overLimit/overLimit%s.txt", base_absolute_path, datetime_str);
        } else {
            snprintf(current_overlimit_filename, sizeof(current_overlimit_filename),
                    "0:/overLimit/overLimit%s.txt", datetime_str);
        }
        overlimit_file_count = 0;
    }

    // 格式化数据条目 - 新格式：YYYY-MM-DD HH:MM:SS 电压值V limit 限值V
    rtc_current_time_get(&rtc_initpara);
    snprintf(data_entry, sizeof(data_entry),
            "20%02d-%02d-%02d %02d:%02d:%02d %.0fV limit %.0fV\r\n",
            bcd_to_dec(rtc_initpara.year),
            rtc_initpara.month,
            bcd_to_dec(rtc_initpara.date),
            bcd_to_dec(rtc_initpara.hour),
            bcd_to_dec(rtc_initpara.minute),
            bcd_to_dec(rtc_initpara.second),
            voltage,
            limit_value);


    result = f_open(&fdst, current_overlimit_filename, FA_OPEN_ALWAYS | FA_WRITE);
    if(result == FR_OK) {
        f_lseek(&fdst, f_size(&fdst)); // 移动到文件末尾
        f_write(&fdst, data_entry, strlen(data_entry), &bw);
        f_close(&fdst);
        overlimit_file_count++;
    } 
}

// 存储加密数据到hideData文件夹
void save_hidedata(float voltage, uint8_t over_limit)
{
    FRESULT result;
    UINT bw;
    char data_entry[128];

    // 只有在hide模式下才存储加密数据
    if(!hide_mode) {
        return;
    }

    // 检查是否需要创建新文件
    if(hidedata_file_count == 0 || hidedata_file_count >= 10) {
        char datetime_str[16];
        generate_datetime_string(datetime_str, sizeof(datetime_str));
        snprintf(current_hidedata_filename, sizeof(current_hidedata_filename),
                "0:/hideData/hideData%s.txt", datetime_str);
        hidedata_file_count = 0;
    }

    // 获取当前RTC时间并格式化为可读格式
    rtc_current_time_get(&rtc_initpara);

    // 格式化加密数据条目（图片显示格式）
    uint32_t unix_timestamp = rtc_to_unix_timestamp();
    uint32_t voltage_hex = voltage_to_hex(voltage);

    // 按照图片格式：时间 电压值V + hide: HEX数据
    snprintf(data_entry, sizeof(data_entry),
            "20%02d-%02d-%02d %02d:%02d:%02d %.1fV\r\nhide: %08lX%08lX%s\r\n",
            bcd_to_dec(rtc_initpara.year),
            rtc_initpara.month,
            bcd_to_dec(rtc_initpara.date),
            bcd_to_dec(rtc_initpara.hour),
            bcd_to_dec(rtc_initpara.minute),
            bcd_to_dec(rtc_initpara.second),
            voltage,
            unix_timestamp,
            voltage_hex,
            over_limit ? "*" : "");

    // 写入文件
    ensure_tf_mounted();
    result = f_open(&fdst, current_hidedata_filename, FA_OPEN_ALWAYS | FA_WRITE);
    if(result == FR_OK) {
        f_lseek(&fdst, f_size(&fdst)); // 移动到文件末尾
        f_write(&fdst, data_entry, strlen(data_entry), &bw);
        f_close(&fdst);
        hidedata_file_count++;
    }
}

// 进入周期采样模式
void enter_periodic_sampling_mode(void)
{
    periodic_sampling_mode = 1;
    sampling_timer = 0;
    led_timer = 0;
    led_state = 0;

    // 确保LED1和LED2初始状态为关闭，避免与led_task冲突
    extern uint8_t ucLed[6];
    ucLed[0] = 0; // 清除led_task中的LED1状态，由采样任务控制
    ucLed[1] = 0; // 清除led_task中的LED2状态，由采样任务控制

    // 初始化LED2为关闭状态（无超限）
    LED2_ON; // 高电平熄灭LED2

    // 清屏并显示初始状态
    OLED_Clear();

    // 立即更新OLED显示（显示当前时间和电压）
    current_adc_voltage = get_adc_voltage(); // 获取当前ADC电压值
    update_oled_display();

    my_printf(DEBUG_USART, "Periodic Sampling\r\n");
    my_printf(DEBUG_USART, "sampling cycle: %ds\r\n", sampling_period_ms / 1000); // 输出当前采样周期
}

// 退出周期采样模式
void exit_periodic_sampling_mode(void)
{
    periodic_sampling_mode = 0;

    // 重置计时器和LED状态
    sampling_timer = 0;
    led_timer = 0;
    led_state = 0;

    // 确保LED1关闭并保持常灭状态
    LED1_OFF;

    // 确保LED2关闭（超限指示灯）
    LED2_ON; // 高电平熄灭LED2

    // 同时清除led_task中的LED1和LED2状态，防止被重新点亮
    extern uint8_t ucLed[6];
    ucLed[0] = 0; // 确保LED1在led_task中也保持关闭状态
    ucLed[1] = 0; // 确保LED2在led_task中也保持关闭状态

    // 清屏并显示系统空闲状态
    OLED_Clear();
    OLED_ShowStr(0, 0, "system idle", 8);

    my_printf(DEBUG_USART, "Periodic Sampling STOP\r\n");
}

// 周期采样任务处理
void periodic_sampling_task(void)
{
    if(!periodic_sampling_mode) return;

    static uint32_t last_ms = 0;
    uint32_t current_ms = get_system_ms();
    uint32_t elapsed_ms = current_ms - last_ms;
    last_ms = current_ms;

    // 更新计时器
    sampling_timer += elapsed_ms;
    led_timer += elapsed_ms;

    // LED1闪烁控制 (1秒周期)
    if(led_timer >= 1000) {
        led_timer = 0;
        led_state = !led_state;
        if(led_state) {
            LED1_ON;
        } else {
            LED1_OFF;
        }
    }

    // ADC采样和显示 (动态周期)
    if(sampling_timer >= sampling_period_ms) {
        sampling_timer = 0;

        // 读取ADC电压值
        current_adc_voltage = get_adc_voltage();

        // 读取config.ini中的Ratio和Limit值进行超限检测
        char ratio_str[32] = {0};
        char limit_str[32] = {0};
        float ratio_value = 1.0f;  // 默认变比为1
        float limit_value = 999.0f; // 默认限值为999

        // 尝试读取Ratio值
        if(read_ratio_value(ratio_str, sizeof(ratio_str)) == 0) {
            ratio_value = atof(ratio_str);
        }

        // 尝试读取Limit值
        if(read_limit_value(limit_str, sizeof(limit_str)) == 0) {
            limit_value = atof(limit_str);
        }

        // 计算实际值 = ADC电压值 × 变比
        float actual_value = current_adc_voltage * ratio_value;

        // 检查是否超限
        uint8_t over_limit = (actual_value > limit_value) ? 1 : 0;

        // 控制LED2：超限时点亮，否则关闭
        if(over_limit) {
            LED2_OFF; // 低电平点亮LED2
        } else {
            LED2_ON;  // 高电平熄灭LED2
        }

        // 根据hide模式选择输出格式
        if(hide_mode) {
            // Hide模式：输出HEX格式（使用实际电压值=变比×ADC电压值）
            uint32_t unix_timestamp = rtc_to_unix_timestamp();
            uint32_t voltage_hex = voltage_to_hex(actual_value);

            if(over_limit) {
                my_printf(DEBUG_USART, "%08lX%08lX*\r\n", unix_timestamp, voltage_hex);
            } else {
                my_printf(DEBUG_USART, "%08lX%08lX\r\n", unix_timestamp, voltage_hex);
            }
        } else {
            // 正常模式：输出新格式 YYYY-MM-DD HH:MM:SS 电压值V
            if(over_limit) {
                my_printf(DEBUG_USART, "20%02d-%02d-%02d %02d:%02d:%02d %.2fV OverLimit(%.2f)!\r\n",
                         bcd_to_dec(rtc_initpara.year),
                         rtc_initpara.month,
                         bcd_to_dec(rtc_initpara.date),
                         bcd_to_dec(rtc_initpara.hour),
                         bcd_to_dec(rtc_initpara.minute),
                         bcd_to_dec(rtc_initpara.second),
                         actual_value,
                         limit_value);
            } else {
                my_printf(DEBUG_USART, "20%02d-%02d-%02d %02d:%02d:%02d %.2fV\r\n",
                         bcd_to_dec(rtc_initpara.year),
                         rtc_initpara.month,
                         bcd_to_dec(rtc_initpara.date),
                         bcd_to_dec(rtc_initpara.hour),
                         bcd_to_dec(rtc_initpara.minute),
                         bcd_to_dec(rtc_initpara.second),
                         actual_value);
            }
        }

        // 存储数据到TF卡
        if(hide_mode) {
            // Hide模式：存储到hideData文件夹（使用实际电压值=变比×ADC电压值）
            save_hidedata(actual_value, over_limit);
        } else {
            // 正常模式：存储到sample文件夹（使用ADC电压值×Ratio）
            save_sample_data(actual_value, over_limit, limit_value);
        }

        // 如果超限，同时存储到overLimit文件夹（使用ADC电压值×Ratio）
        if(over_limit) {
            save_overlimit_data(actual_value, limit_value);
        }

        // 更新OLED显示（与采样同步）
        update_oled_display();
}
}
// KEY1按键检测和处理
void key1_task(void)
{
    static uint32_t last_ms = 0;
    uint32_t current_ms = get_system_ms();
    uint32_t elapsed_ms = current_ms - last_ms;
    last_ms = current_ms;

    // 更新消抖计时器
    if(key1_debounce_timer > 0) {
        if(elapsed_ms >= key1_debounce_timer) {
            key1_debounce_timer = 0;
        } else {
            key1_debounce_timer -= elapsed_ms;
        }
    }

    // 读取KEY1当前状态
    uint8_t key1_current_state = KEY1_READ;

    // 检测按键状态变化
    if(key1_current_state != key1_last_state && key1_debounce_timer == 0) {
        // 状态发生变化，开始消抖
        key1_debounce_timer = 50; // 50ms消抖时间

        // 检测按键按下 (从高电平变为低电平)
        if(key1_last_state == 1 && key1_current_state == 0) {
            key1_pressed = 1; // 设置按键按下标志
        }

        key1_last_state = key1_current_state;
    }

    // 处理按键按下事件
    if(key1_pressed) {
        key1_pressed = 0; // 清除按键按下标志

        // 切换采样模式状态
        if(periodic_sampling_mode == 0) {
            // 当前未在采样模式，启动采样
            enter_periodic_sampling_mode();
        } else {
            // 当前在采样模式，停止采样
            exit_periodic_sampling_mode();
        }
    }
}

// KEY2按键检测和处理 (5S采样周期)
void key2_task(void)
{
    static uint32_t last_ms = 0;
    uint32_t current_ms = get_system_ms();
    uint32_t elapsed_ms = current_ms - last_ms;
    last_ms = current_ms;

    // 更新消抖计时器
    if(key2_debounce_timer > 0) {
        if(elapsed_ms >= key2_debounce_timer) {
            key2_debounce_timer = 0;
        } else {
            key2_debounce_timer -= elapsed_ms;
        }
    }

    // 读取KEY2当前状态
    uint8_t key2_current_state = KEY2_READ;

    // 检测按键状态变化
    if(key2_current_state != key2_last_state && key2_debounce_timer == 0) {
        // 状态发生变化，开始消抖
        key2_debounce_timer = 50; // 50ms消抖时间

        // 检测按键按下 (从高电平变为低电平)
        if(key2_last_state == 1 && key2_current_state == 0) {
            key2_pressed = 1; // 设置按键按下标志
        }

        key2_last_state = key2_current_state;
    }

    // 处理按键按下事件
    if(key2_pressed) {
        key2_pressed = 0; // 清除按键按下标志

        // 设置5秒采样周期
        sampling_period_ms = 5000;
        my_printf(DEBUG_USART, "Sampling Period: 5S\r\n");

        // 保存采样周期到Flash
        save_sampling_period_to_flash(sampling_period_ms);

        // 如果正在采样模式，重置采样计时器并立即更新OLED
        if(periodic_sampling_mode) {
            sampling_timer = 0;
            // 立即更新OLED显示以反映新的采样周期设置
            update_oled_display();
        }
    }
}

// KEY3按键检测和处理 (10S采样周期)
void key3_task(void)
{
    static uint32_t last_ms = 0;
    uint32_t current_ms = get_system_ms();
    uint32_t elapsed_ms = current_ms - last_ms;
    last_ms = current_ms;

    // 更新消抖计时器
    if(key3_debounce_timer > 0) {
        if(elapsed_ms >= key3_debounce_timer) {
            key3_debounce_timer = 0;
        } else {
            key3_debounce_timer -= elapsed_ms;
        }
    }

    // 读取KEY3当前状态
    uint8_t key3_current_state = KEY3_READ;

    // 检测按键状态变化
    if(key3_current_state != key3_last_state && key3_debounce_timer == 0) {
        // 状态发生变化，开始消抖
        key3_debounce_timer = 50; // 50ms消抖时间

        // 检测按键按下 (从高电平变为低电平)
        if(key3_last_state == 1 && key3_current_state == 0) {
            key3_pressed = 1; // 设置按键按下标志
        }

        key3_last_state = key3_current_state;
    }

    // 处理按键按下事件
    if(key3_pressed) {
        key3_pressed = 0; // 清除按键按下标志

        // 设置10秒采样周期
        sampling_period_ms = 10000;
        my_printf(DEBUG_USART, "Sampling Period: 10S\r\n");

        // 保存采样周期到Flash
        save_sampling_period_to_flash(sampling_period_ms);

        // 如果正在采样模式，重置采样计时器并立即更新OLED
        if(periodic_sampling_mode) {
            sampling_timer = 0;
            // 立即更新OLED显示以反映新的采样周期设置
            update_oled_display();
        }
    }
}

// KEY4按键检测和处理 (15S采样周期)
void key4_task(void)
{
    static uint32_t last_ms = 0;
    uint32_t current_ms = get_system_ms();
    uint32_t elapsed_ms = current_ms - last_ms;
    last_ms = current_ms;

    // 更新消抖计时器
    if(key4_debounce_timer > 0) {
        if(elapsed_ms >= key4_debounce_timer) {
            key4_debounce_timer = 0;
        } else {
            key4_debounce_timer -= elapsed_ms;
        }
    }

    // 读取KEY4当前状态
    uint8_t key4_current_state = KEY4_READ;

    // 检测按键状态变化
    if(key4_current_state != key4_last_state && key4_debounce_timer == 0) {
        // 状态发生变化，开始消抖
        key4_debounce_timer = 50; // 50ms消抖时间

        // 检测按键按下 (从高电平变为低电平)
        if(key4_last_state == 1 && key4_current_state == 0) {
            key4_pressed = 1; // 设置按键按下标志
        }

        key4_last_state = key4_current_state;
    }

    // 处理按键按下事件
    if(key4_pressed) {
        key4_pressed = 0; // 清除按键按下标志

        // 设置15秒采样周期
        sampling_period_ms = 15000;
        my_printf(DEBUG_USART, "Sampling Period: 15S\r\n");

        // 保存采样周期到Flash
        save_sampling_period_to_flash(sampling_period_ms);

        // 如果正在采样模式，重置采样计时器并立即更新OLED
        if(periodic_sampling_mode) {
            sampling_timer = 0;
            // 立即更新OLED显示以反映新的采样周期设置
            update_oled_display();
        }
    }
}

// 更新OLED显示（与采样周期同步）
void update_oled_display(void)
{
    if(!periodic_sampling_mode) return;

    char time_str[32];
    char voltage_str[32];

    // 获取当前RTC时间
    rtc_current_time_get(&rtc_initpara);

    // 格式化时间字符串
    sprintf(time_str, "%02d:%02d:%02d",
            bcd_to_dec(rtc_initpara.hour),
            bcd_to_dec(rtc_initpara.minute),
            bcd_to_dec(rtc_initpara.second));

    // 读取config.ini中的Ratio值计算实际显示值
    char ratio_str[32] = {0};
    float ratio_value = 1.0f;  // 默认变比为1

    // 尝试读取Ratio值
    if(read_ratio_value(ratio_str, sizeof(ratio_str)) == 0) {
        ratio_value = atof(ratio_str);
    }

    // 计算实际值 = ADC电压值 × 变比
    float actual_voltage = current_adc_voltage * ratio_value;

    // 格式化电压字符串（使用ADC电压值×Ratio）
    sprintf(voltage_str, "%.2fV", actual_voltage);

    // 显示到OLED（第一行：时间，第二行：电压）
    OLED_ShowStr(0, 0, time_str, 8); // 第一行显示RTC时间 (8号字体)
    OLED_ShowStr(0, 1, voltage_str, 8); // 第二行显示ADC电压值×Ratio (8号字体)
}

// 保存参数到Flash
int save_param_to_flash(const char* ratio_value, const char* limit_value)
{
    uint8_t ratio_buffer[PARAM_MAX_SIZE] = {0};
    uint8_t limit_buffer[PARAM_MAX_SIZE] = {0};
    uint8_t period_buffer[4] = {0}; // 保存采样周期数据
    uint8_t log_id_buffer[4] = {0}; // 保存日志ID数据
    uint8_t rtc_buffer[7] = {0}; // 保存RTC时间数据

    // 准备数据
    strncpy((char*)ratio_buffer, ratio_value, PARAM_MAX_SIZE - 1);
    strncpy((char*)limit_buffer, limit_value, PARAM_MAX_SIZE - 1);

    // 在擦除前先备份采样周期、日志ID和RTC时间数据
    spi_flash_buffer_read(period_buffer, FLASH_PERIOD_ADDR, 4);
    spi_flash_buffer_read(log_id_buffer, FLASH_LOG_ID_ADDR, 4);
    spi_flash_buffer_read(rtc_buffer, FLASH_RTC_TIME_ADDR, 7);

    // 擦除扇区
    spi_flash_sector_erase(FLASH_PARAM_SECTOR_ADDR);

    // 等待擦除完成
    spi_flash_wait_for_write_end();

    // 写入Ratio值
    spi_flash_buffer_write(ratio_buffer, FLASH_RATIO_ADDR, PARAM_MAX_SIZE);
    spi_flash_wait_for_write_end();

    // 写入Limit值
    spi_flash_buffer_write(limit_buffer, FLASH_LIMIT_ADDR, PARAM_MAX_SIZE);
    spi_flash_wait_for_write_end();

    // 恢复采样周期数据
    spi_flash_buffer_write(period_buffer, FLASH_PERIOD_ADDR, 4);
    spi_flash_wait_for_write_end();

    // 恢复日志ID数据
    spi_flash_buffer_write(log_id_buffer, FLASH_LOG_ID_ADDR, 4);
    spi_flash_wait_for_write_end();

    // 恢复RTC时间数据
    spi_flash_buffer_write(rtc_buffer, FLASH_RTC_TIME_ADDR, 7);
    spi_flash_wait_for_write_end();

    return 0;
}

// 从Flash读取参数
int read_param_from_flash(char* ratio_value, char* limit_value, int value_size)
{
    uint8_t ratio_buffer[PARAM_MAX_SIZE] = {0};
    uint8_t limit_buffer[PARAM_MAX_SIZE] = {0};

    // 从Flash读取Ratio值
    spi_flash_buffer_read(ratio_buffer, FLASH_RATIO_ADDR, PARAM_MAX_SIZE);

    // 从Flash读取Limit值
    spi_flash_buffer_read(limit_buffer, FLASH_LIMIT_ADDR, PARAM_MAX_SIZE);

    // 检查数据是否有效（不全为0xFF或0x00）
    int ratio_valid = 0, limit_valid = 0;

    // 检查Ratio数据有效性
    if(ratio_buffer[0] != 0xFF && ratio_buffer[0] != 0x00) {
        ratio_valid = 1;
    }

    // 检查Limit数据有效性
    if(limit_buffer[0] != 0xFF && limit_buffer[0] != 0x00) {
        limit_valid = 1;
    }

    // 复制到输出缓冲区
    if(ratio_valid) {
        strncpy(ratio_value, (char*)ratio_buffer, value_size - 1);
        ratio_value[value_size - 1] = '\0';
    } else {
        strcpy(ratio_value, "(empty)");
    }

    if(limit_valid) {
        strncpy(limit_value, (char*)limit_buffer, value_size - 1);
        limit_value[value_size - 1] = '\0';
    } else {
        strcpy(limit_value, "(empty)");
    }

    return 0;
}
 
// 配置保存模式
void config_save_mode(void)
{
    char ratio_value[32] = {0};
    char limit_value[32] = {0};
    int ratio_found = 0, limit_found = 0;

    // 读取Ratio值
    if(read_ratio_value(ratio_value, sizeof(ratio_value)) == 0) {
        my_printf(DEBUG_USART, "Ratio = %s\r\n", ratio_value);
        ratio_found = 1;
    }

    // 读取Limit值
    if(read_limit_value(limit_value, sizeof(limit_value)) == 0) {
        my_printf(DEBUG_USART, "Limit = %s\r\n", limit_value);
        limit_found = 1;
    }

    if(ratio_found && limit_found) {
        // 实际保存参数到Flash
        if(save_param_to_flash(ratio_value, limit_value) == 0) {
            my_printf(DEBUG_USART, "save parameters to flash\r\n");
        } else {
            my_printf(DEBUG_USART, "flash save failed\r\n");
        }
    } else {
        my_printf(DEBUG_USART, "config.ini file not found\r\n");
    }
}

// 配置读取模式
void config_read_mode(void)
{
    char ratio_value[32] = {0};
    char limit_value[32] = {0};
    uint8_t ratio_buffer[PARAM_MAX_SIZE] = {0};
    uint8_t limit_buffer[PARAM_MAX_SIZE] = {0};

    my_printf(DEBUG_USART, "read parameters from flash\r\n");

    // 直接读取Flash原始数据用于调试
    spi_flash_buffer_read(ratio_buffer, FLASH_RATIO_ADDR, PARAM_MAX_SIZE);
    spi_flash_buffer_read(limit_buffer, FLASH_LIMIT_ADDR, PARAM_MAX_SIZE);

    // 从Flash读取参数
    if(read_param_from_flash(ratio_value, limit_value, sizeof(ratio_value)) == 0) {
        my_printf(DEBUG_USART, "Ratio = %s\r\n", ratio_value);
        my_printf(DEBUG_USART, "Limit = %s\r\n", limit_value);
    } else {
        my_printf(DEBUG_USART, "flash read failed\r\n");
    }
}

// 显示当前RTC时间
void show_current_rtc_time(void)
{
    rtc_current_time_get(&rtc_initpara);
    my_printf(DEBUG_USART, "Current time: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
             bcd_to_dec(rtc_initpara.year),
             rtc_initpara.month,
             bcd_to_dec(rtc_initpara.date),
             bcd_to_dec(rtc_initpara.hour),
             bcd_to_dec(rtc_initpara.minute),
             bcd_to_dec(rtc_initpara.second));
}

// 系统自检函数
void system_selftest(void)
{
    my_printf(DEBUG_USART, "====system selftest====\r\n");

    // 检测Flash ID
    uint32_t flash_id = spi_flash_read_id();
    if(flash_id != 0 && flash_id != 0xFFFFFF) {
        my_printf(DEBUG_USART, "flash............ok\r\n");
    } else {
        my_printf(DEBUG_USART, "flash............error\r\n");
    }

    // 检测TF卡状态
    DSTATUS sd_status = disk_initialize(0);
    if(sd_status == 0) {
        my_printf(DEBUG_USART, "TF card............ok\r\n");
    } else {
        my_printf(DEBUG_USART, "TF card............error\r\n");
    }

    // 输出Flash ID号
    my_printf(DEBUG_USART, "Flash ID: 0x%06lX\r\n", flash_id);

    // 根据TF卡状态输出相应信息
    if(sd_status == 0) {
        // TF卡检测通过，输出TF卡内存
        uint32_t capacity = sd_card_capacity_get();
        my_printf(DEBUG_USART, "TF card memory: %lu KB \r\n", capacity, capacity / 1024.0f);
    } else {
        // 不能检测到TF卡
        my_printf(DEBUG_USART, "can not find TF card\r\n");
    }
        my_printf(DEBUG_USART, "RTC: 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
             bcd_to_dec(rtc_initpara.year),
             rtc_initpara.month,
             bcd_to_dec(rtc_initpara.date),
             bcd_to_dec(rtc_initpara.hour),
             bcd_to_dec(rtc_initpara.minute),
             bcd_to_dec(rtc_initpara.second));

    // 最后输出结束标识
    my_printf(DEBUG_USART, "====system selftest====\r\n");
}

void uart_task(void)
{
    if(!rx_flag) return;

    // 检查是否接收到"test"指令
    if(strncmp((char*)uart_dma_buffer, "test", 4) == 0) {
        system_selftest(); // 执行系统自检
        write_log("Execute system selftest");
    }
    // 检查是否接收到"RTC Config"指令
    else if(strncmp((char*)uart_dma_buffer, "RTC Config", 10) == 0) {
        my_printf(DEBUG_USART, "Input Datetime\r\n");
        rtc_config_mode = 1; // 进入RTC配置模式
        write_log("Enter RTC config mode");
    }
    // 检查是否接收到"RTC now"指令
    else if(strncmp((char*)uart_dma_buffer, "RTC now", 7) == 0) {
        show_current_rtc_time(); // 显示当前RTC时间
        write_log("Show current RTC time");
    }
    // 检查是否接收到"RTC save"指令
    else if(strncmp((char*)uart_dma_buffer, "RTC save", 8) == 0) {
        if(save_rtc_time_to_flash() == 0) {
            my_printf(DEBUG_USART, "RTC time saved to flash\r\n");
            write_log("RTC time saved to flash");
        } else {
            my_printf(DEBUG_USART, "Failed to save RTC time to flash\r\n");
        }
    }
    // 检查是否接收到"RTC restore"指令
    else if(strncmp((char*)uart_dma_buffer, "RTC restore", 11) == 0) {
        if(restore_rtc_time_from_flash() == 0) {
            my_printf(DEBUG_USART, "RTC time restored from flash\r\n");
            write_log("RTC time restored from flash");
        } else {
            my_printf(DEBUG_USART, "Failed to restore RTC time from flash\r\n");
        }
    }

    // 检查是否接收到"config save"指令 (必须在"conf"之前检查)
    else if(strncmp((char*)uart_dma_buffer, "config save", 11) == 0) {
        config_save_mode(); // 配置保存模式
        write_log("Config save command");
    }
    // 检查是否接收到"config read"指令 (必须在"conf"之前检查)
    else if(strncmp((char*)uart_dma_buffer, "config read", 11) == 0) {
        config_read_mode(); // 配置读取模式
        write_log("Config read command");
    }
    // 检查是否接收到"conf"指令
    else if(strncmp((char*)uart_dma_buffer, "conf", 4) == 0) {
        read_config_file(); // 读取配置文件
        write_log("Read config file");
    }
    // 检查是否接收到"ratio"指令
    else if(strncmp((char*)uart_dma_buffer, "ratio", 5) == 0) {
        enter_ratio_mode(); // 进入变比模式
        write_log("Enter ratio config mode");
    }
    // 检查是否接收到"limit"指令
    else if(strncmp((char*)uart_dma_buffer, "limit", 5) == 0) {
        enter_limit_mode(); // 进入报警阈值模式
        write_log("Enter limit config mode");
    }
    // 检查是否接收到"start"指令
    else if(strncmp((char*)uart_dma_buffer, "start", 5) == 0) {
        enter_periodic_sampling_mode(); // 进入周期采样模式
        write_log("Start periodic sampling mode");
    }
    // 检查是否接收到"stop"指令
    else if(strncmp((char*)uart_dma_buffer, "stop", 4) == 0) {
        exit_periodic_sampling_mode(); // 退出周期采样模式
        write_log("Stop periodic sampling mode");
    }
    // 检查是否接收到"hide"指令
    else if(strncmp((char*)uart_dma_buffer, "hide", 4) == 0) {
        hide_mode = 1; // 进入Hide模式
        write_log("Enter hide mode");
    }
    // 检查是否接收到"unhide"指令
    else if(strncmp((char*)uart_dma_buffer, "unhide", 6) == 0) {
        hide_mode = 0; // 退出Hide模式
        write_log("Exit hide mode");
    }
    // 如果在变比配置模式下，处理数值输入
    else if(ratio_config_mode == 1) {
        process_ratio_input((char*)uart_dma_buffer);
    }
    // 如果在报警阈值配置模式下，处理数值输入
    else if(limit_config_mode == 1) {
        process_limit_input((char*)uart_dma_buffer);
    }
    // 如果在RTC配置模式下，解析时间参数
    else if(rtc_config_mode == 1) {
        if(parse_and_set_rtc_time((char*)uart_dma_buffer) == 0) {
            rtc_config_mode = 0; // 配置成功，退出配置模式
        }
        // 如果配置失败，保持在配置模式，等待重新输入
    }
    else {
        my_printf(DEBUG_USART, "%s", uart_dma_buffer); // 回显接收到的数据
    }

    rx_flag = 0; // 清除接收标志
    memset(uart_dma_buffer, 0, 512);
}
