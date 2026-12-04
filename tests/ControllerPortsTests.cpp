#include "Core/IO/ControllerPorts.h"
#include <stdexcept>

using namespace R2MEGA::Core;

static void require(bool condition)
{
    if (!condition)
        throw std::runtime_error("Falha nas portas dos controles");
}

int main()
{
    ControllerPorts ports;
    ports.reset();
    require(ports.readByte(3) == 0x7f && ports.readByte(5) == 0x7f);
    ports.writeByte(9, 0x40);  // TH da porta 1 como saída.
    ports.writeByte(11, 0x40); // TH da porta 2 como saída.
    ports.setButtons(0, ControllerInput::Up | ControllerInput::Left |
                            ControllerInput::A | ControllerInput::B |
                            ControllerInput::C | ControllerInput::Start);
    ports.setButtons(1, ControllerInput::Right | ControllerInput::C);
    require(ports.readByte(3) == 0x02); // TH baixo: cima, A e Start.
    require(ports.readByte(5) == 0x33);
    ports.writeByte(3, 0x40);
    ports.writeByte(5, 0x40);
    require(ports.readByte(3) == 0x4a); // TH alto: cima, esquerda, B e C.
    require(ports.readByte(5) == 0x57); // P2 é independente.
    ports.writeByte(9, 0);
    require(ports.readByte(3) == 0x4a); // TH em entrada permanece alto.
    ports.reset();
    require(ports.buttons(0) == 0 && ports.buttons(1) == 0 && ports.readByte(3) == 0x7f);

    ports.setButtons(0, ControllerInput::Start | ControllerInput::B);
    ports.setButtons(1, ControllerInput::C);
    ports.writeByte(9, 0x40, 1000);
    ports.writeByte(9, 0, 1100);              // Solta TH após dirigi-lo em nível baixo.
    require(ports.readByte(3, 1100) == 0x53); // TH alto, multiplexador ainda em A/Start.
    require(ports.readByte(5, 1100) == 0x5f);
    ports.writeByte(3, 0, 1200); // Escrever com TH em entrada não reinicia o atraso.
    require(ports.readByte(3, 1271) == 0x53 && ports.readByte(3, 1272) == 0x6f);
    ports.writeByte(9, 0x40, 1300);
    ports.writeByte(9, 0, 1400);
    ports.writeByte(3, 0x40, 1410);
    ports.writeByte(9, 0x40, 1420); // Dirigir TH em nível alto cancela o atraso.
    require(ports.readByte(3, 1420) == 0x6f);
    ports.reset();

    ports.setSixButton(0, true);
    ports.setButtons(0, ControllerInput::B | ControllerInput::X | ControllerInput::Z);
    ports.setButtons(1, ControllerInput::X | ControllerInput::Y | ControllerInput::Z);
    ports.writeByte(9, 0x40);
    ports.writeByte(11, 0x40);
    for (unsigned pulse = 0; pulse < 2; ++pulse)
    {
        require(ports.readByte(3) == 0x33);
        ports.writeByte(3, 0x40);
        require(ports.readByte(3) == 0x6f);
        ports.writeByte(3, 0);
    }
    require(ports.readByte(3) == 0x30 && ports.readByte(5) == 0x33);
    ports.writeByte(3, 0x40);
    require(ports.readByte(3) == 0x6a && ports.readByte(5) == 0x33);
    ports.setButtons(0, ControllerInput::Y);
    require(ports.readByte(3) == 0x7d);
    ports.writeByte(3, 0);
    require(ports.readByte(3) == 0x3f);
    ports.writeByte(3, 0x40);
    require(ports.readByte(3) == 0x7f);

    ports.reset();
    ports.writeByte(9, 0x40);
    for (unsigned pulse = 0; pulse < 2; ++pulse)
    {
        ports.writeByte(3, 0x40);
        ports.writeByte(3, 0);
    }
    require(ports.readByte(3) == 0x30);
    require(ports.readByte(3, 110000) == 0x33);
    ports.writeByte(3, 0x40, 110000);
    ports.writeByte(3, 0, 110000);
    require(ports.readByte(3, 110000) == 0x33);
    ports.writeByte(3, 0x40, 110000);
    ports.writeByte(3, 0, 110000);
    require(ports.readByte(3, 110000) == 0x30);
    ports.setSixButton(0, false);
    require(ports.readByte(3, 110000) == 0x33);
}