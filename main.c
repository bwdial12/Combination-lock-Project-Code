#include <xc.h>
#include <stdint.h>
#include "LCD.h"
#include "pic18f4321-Config.h"

// ================= BUTTONS =================
#define BTN_INC_PORT    PORTBbits.RB0
#define BTN_RIGHT_PORT  PORTBbits.RB1
#define BTN_LEFT_PORT   PORTBbits.RB2
#define BTN_ENTER_PORT  PORTBbits.RB3

// ================= EEPROM =================
#define EEPROM_CTRL_WRITE  0xA0
#define EEPROM_CTRL_READ   0xA1

#define EE_ADDR_D1         0x0000
#define EE_ADDR_D2         0x0001
#define EE_ADDR_D3         0x0002
#define EE_ADDR_D4         0x0003
#define EE_INIT_FLAG_ADDR  0x0010
#define EE_INIT_FLAG_VALUE 0xAA

// ================= GLOBALS =================
uint8_t enteredCode[4] = {0,0,0,0};
uint8_t storedCode[4];
uint8_t cursorPos = 0;

// ================= FUNCTION PROTOTYPES =================
void MCU_Init(void);

void LCD_Show_Message(char *line1, char *line2);
void LCD_Show_Code(uint8_t *code, uint8_t pos);

void I2C_Init(void);
void I2C_Wait(void);
void I2C_Start(void);
void I2C_ReStart(void);
void I2C_Stop(void);
void I2C_Write(uint8_t data);
uint8_t I2C_Read(uint8_t ack);

void Write_Byte_To_24LC256_EEPROM(uint16_t addr, uint8_t data);
uint8_t Read_Byte_From_24LC256_EEPROM(uint16_t addr);
void EEPROM_Save_Code(uint8_t *code);
void EEPROM_Read_Code(uint8_t *code);
void EEPROM_Init_Default_Code(void);

void Reset_Entered_Code(void);
uint8_t Compare_Codes(uint8_t *a, uint8_t *b);
void Enter_Code(void);
void Change_Code_Mode(void);

uint8_t Button_Pressed(uint8_t btn);
uint8_t Read_Button_Raw(uint8_t btn);

// ================= MAIN =================
void main(void)
{
    MCU_Init();
    LCD_init();
    I2C_Init();

    LCD_Show_Message("Passcode Lock", "System Ready");
    __delay_ms(1500);

    EEPROM_Init_Default_Code();

    while(1)
    {
        EEPROM_Read_Code(storedCode);
        Reset_Entered_Code();

        LCD_Show_Message("Enter Code", "");
        __delay_ms(1000);

        Enter_Code();

        if(Compare_Codes(enteredCode, storedCode))
        {
            LCD_Show_Message("Access Granted", "Welcome");
            __delay_ms(1500);

            LCD_Show_Message("Press ENTER to", "Change Code");

            uint8_t changeMode = 0;
            for(uint16_t t = 0; t < 150; t++)
            {
                if(Button_Pressed(3))
                {
                    changeMode = 1;
                    break;
                }
                __delay_ms(20);
            }

            if(changeMode)
            {
                Change_Code_Mode();
            }
        }
        else
        {
            LCD_Show_Message("Wrong Code", "Try Again");
            __delay_ms(1500);
        }
    }
}

// ================= MCU INIT =================
void MCU_Init(void)
{
    OSCCON = 0x72;    // 8 MHz internal

    ADCON1 = 0x0F;    // all digital
    CMCON  = 0x07;

    TRISB = 0x0F;     // RB0-RB3 as inputs (buttons)
    TRISCbits.TRISC3 = 1;  // SCL
    TRISCbits.TRISC4 = 1;  // SDA

    INTCON2bits.RBPU = 0;  // enable PORTB internal pull-ups
}

// ================= LCD HELPERS =================
void LCD_Show_Message(char *line1, char *line2)
{
    LCD_clear();
    LCD_cursor_set(1,1);
    LCD_write_string(line1);
    LCD_cursor_set(2,1);
    LCD_write_string(line2);
}

void LCD_Show_Code(uint8_t *code, uint8_t pos)
{
    LCD_clear();

    LCD_cursor_set(1,1);
    LCD_write_string("Code: ");
    LCD_write_char(code[0] + '0');
    LCD_write_char(' ');
    LCD_write_char(code[1] + '0');
    LCD_write_char(' ');
    LCD_write_char(code[2] + '0');
    LCD_write_char(' ');
    LCD_write_char(code[3] + '0');

    if(pos == 0) LCD_cursor_set(2, 7);
    if(pos == 1) LCD_cursor_set(2, 9);
    if(pos == 2) LCD_cursor_set(2,11);
    if(pos == 3) LCD_cursor_set(2,13);

    LCD_write_char('^');
}

// ================= I2C =================
void I2C_Init(void)
{
    SSPCON1bits.SSPEN = 0;  // Disable MSSP first
    __delay_ms(10);

    TRISCbits.TRISC3 = 1;  // SCL input
    TRISCbits.TRISC4 = 1;  // SDA input

    SSPCON1 = 0x28;   // I2C Master mode
    SSPCON2 = 0x00;
    SSPSTAT = 0x00;
    SSPADD  = 19;     // 100kHz @ 8MHz

    __delay_ms(10);   // Let bus settle
}

void I2C_Wait(void)
{
    uint16_t timeout = 0;
    while((SSPCON2 & 0x1F) || SSPSTATbits.R_W)
    {
        timeout++;
        if(timeout > 10000)
        {
            SSPCON1bits.SSPEN = 0;
            __delay_ms(1);
            SSPCON1bits.SSPEN = 1;
            break;
        }
    }
}

void I2C_Start(void)   { I2C_Wait(); SSPCON2bits.SEN  = 1; }
void I2C_ReStart(void) { I2C_Wait(); SSPCON2bits.RSEN = 1; }
void I2C_Stop(void)    { I2C_Wait(); SSPCON2bits.PEN  = 1; }

void I2C_Write(uint8_t data)
{
    I2C_Wait();
    SSPBUF = data;
    while(SSPSTATbits.BF);
    I2C_Wait();
}

uint8_t I2C_Read(uint8_t ack)
{
    uint8_t data;
    I2C_Wait();
    SSPCON2bits.RCEN = 1;
    I2C_Wait();
    data = SSPBUF;
    I2C_Wait();
    SSPCON2bits.ACKDT = (ack) ? 0 : 1;
    SSPCON2bits.ACKEN = 1;
    return data;
}

// ================= EEPROM =================
void Write_Byte_To_24LC256_EEPROM(uint16_t addr, uint8_t data)
{
    I2C_Start();
    I2C_Write(EEPROM_CTRL_WRITE);
    I2C_Write(addr >> 8);
    I2C_Write(addr & 0xFF);
    I2C_Write(data);
    I2C_Stop();
    __delay_ms(10);
}

uint8_t Read_Byte_From_24LC256_EEPROM(uint16_t addr)
{
    uint8_t data;
    I2C_Start();
    I2C_Write(EEPROM_CTRL_WRITE);
    I2C_Write(addr >> 8);
    I2C_Write(addr & 0xFF);
    I2C_ReStart();
    I2C_Write(EEPROM_CTRL_READ);
    data = I2C_Read(0);
    I2C_Stop();
    return data;
}

void EEPROM_Save_Code(uint8_t *code)
{
    Write_Byte_To_24LC256_EEPROM(EE_ADDR_D1, code[0]);
    Write_Byte_To_24LC256_EEPROM(EE_ADDR_D2, code[1]);
    Write_Byte_To_24LC256_EEPROM(EE_ADDR_D3, code[2]);
    Write_Byte_To_24LC256_EEPROM(EE_ADDR_D4, code[3]);
}

void EEPROM_Read_Code(uint8_t *code)
{
    code[0] = Read_Byte_From_24LC256_EEPROM(EE_ADDR_D1);
    code[1] = Read_Byte_From_24LC256_EEPROM(EE_ADDR_D2);
    code[2] = Read_Byte_From_24LC256_EEPROM(EE_ADDR_D3);
    code[3] = Read_Byte_From_24LC256_EEPROM(EE_ADDR_D4);
}

void EEPROM_Init_Default_Code(void)
{
    if(Read_Byte_From_24LC256_EEPROM(EE_INIT_FLAG_ADDR) != EE_INIT_FLAG_VALUE)
    {
        uint8_t defaultCode[4] = {1, 2, 3, 4};
        EEPROM_Save_Code(defaultCode);
        Write_Byte_To_24LC256_EEPROM(EE_INIT_FLAG_ADDR, EE_INIT_FLAG_VALUE);

        LCD_Show_Message("EEPROM Init", "Code Set: 1234");
        __delay_ms(1500);
    }
}

// ================= LOGIC =================
void Reset_Entered_Code(void)
{
    for(int i = 0; i < 4; i++) enteredCode[i] = 0;
    cursorPos = 0;
}

uint8_t Compare_Codes(uint8_t *a, uint8_t *b)
{
    for(int i = 0; i < 4; i++)
        if(a[i] != b[i]) return 0;
    return 1;
}

void Enter_Code(void)
{
    while(1)
    {
        LCD_Show_Code(enteredCode, cursorPos);

        if(Button_Pressed(0)) enteredCode[cursorPos] = (enteredCode[cursorPos] + 1) % 10;
        if(Button_Pressed(1) && cursorPos < 3) cursorPos++;
        if(Button_Pressed(2) && cursorPos > 0) cursorPos--;
        if(Button_Pressed(3)) return;
    }
}

void Change_Code_Mode(void)
{
    uint8_t newCode[4] = {0, 0, 0, 0};
    uint8_t pos = 0;

    LCD_Show_Message("Change Code", "Set New Code");
    __delay_ms(1200);

    while(1)
    {
        LCD_Show_Code(newCode, pos);

        if(Button_Pressed(0)) newCode[pos] = (newCode[pos] + 1) % 10;
        if(Button_Pressed(1) && pos < 3) pos++;
        if(Button_Pressed(2) && pos > 0) pos--;
        if(Button_Pressed(3))
        {
            EEPROM_Save_Code(newCode);
            LCD_Show_Message("Code Saved!", "Done");
            __delay_ms(1500);
            return;
        }
    }
}

// ================= BUTTON =================
uint8_t Read_Button_Raw(uint8_t btn)
{
    if(btn == 0) return BTN_INC_PORT;
    if(btn == 1) return BTN_RIGHT_PORT;
    if(btn == 2) return BTN_LEFT_PORT;
    if(btn == 3) return BTN_ENTER_PORT;
    return 1;
}

uint8_t Button_Pressed(uint8_t btn)
{
    if(Read_Button_Raw(btn) == 0)
    {
        __delay_ms(20);
        if(Read_Button_Raw(btn) == 0)
        {
            while(Read_Button_Raw(btn) == 0);
            __delay_ms(20);
            return 1;
        }
    }
    return 0;
}
