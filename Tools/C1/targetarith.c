// targetarith.c - constant folding in the PDP-1's arithmetic.
// A constant is the bit pattern the target holds, interpreted by its TaKind.
// TaBits holds the pattern in the low bits of a host unsigned long long.
// The host's integers are used only for values known to be in range.
//
// The machine facts modeled are from DEC's PDP-1 handbook (F-15D).
// Signed words are ones' complement.
// add never leaves -0, and sub leaves -0 only for (-0) - (+0).
// sal and sar keep the sign and fill with it, so a shift of a negative
// number shifts the complement of its magnitude.
// cma of +0 is -0.
// Division and remainder of negative operands follow C99, truncating
// toward zero.
// The hardware's signs for them are not confirmed, so that choice is
// provisional.

#include "targetarith.h"

#define MASK(n) ((((TaBits)1) << (n)) - 1)

// Returns the number of bits a constant of this kind occupies.
int
taWidth(TaKind kind)
{
    switch( kind )
    {
    case TA_S9:
    case TA_U9:
        return 9;
    case TA_S36:
    case TA_U36:
        return 36;
    default:
        return 18;
    }
}

// Returns nonzero for the ones' complement kinds.
int
taIsSigned(TaKind kind)
{
    return ( (kind == TA_S18) || (kind == TA_S9) || (kind == TA_S36) );
}

// Returns the number of value bits of a kind.
// These are the magnitude bits of a signed kind, and all the bits an
// unsigned kind can use.
static int
taValueBits(TaKind kind)
{
    switch( kind )
    {
    case TA_S18:
        return 17;
    case TA_U17:
        return 17;
    case TA_U18:
        return 18;
    case TA_S9:
        return 8;
    case TA_U9:
        return 9;
    case TA_S36:
        return 35;
    case TA_U36:
        return 36;
    default:
        return 18;
    }
}

// Returns the largest value of the kind.
long long
taMaxValue(TaKind kind)
{
    return (long long)MASK(taValueBits(kind));
}

// Returns the pattern of the signed kind whose value is v, v in range.
static TaBits
taSignedPattern(TaKind kind, long long v)
{
    if( v >= 0 )
    {
        return (TaBits)v;
    }
    return ( (~(TaBits)(-v)) & MASK(taWidth(kind)) );
}

// Stores in *bitsP the pattern holding value exactly.
// Returns 1 when the value is representable in the kind, or 0 when it is
// not, with *bitsP left unchanged.
int
taFromValue(TaKind kind, long long value, TaBits *bitsP)
{
long long max;

    max = taMaxValue(kind);
    if( taIsSigned(kind) )
    {
        if( (value > max) || (value < -max) )
        {
            return 0;
        }
        *bitsP = taSignedPattern(kind, value);
        return 1;
    }
    if( (value < 0) || (value > max) )
    {
        return 0;
    }
    *bitsP = (TaBits)value;
    return 1;
}

// Returns the value a pattern holds, -0 being 0.
// A __word reads as unsigned.
long long
taToValue(TaKind kind, TaBits bits)
{
int width;
TaBits full;

    width = taWidth(kind);
    full = MASK(width);
    bits = (bits & full);
    if( taIsSigned(kind) )
    {
        if( (bits >> (width - 1)) & 1 )
        {
            return -(long long)((~bits) & full);
        }
        return (long long)bits;
    }
    return (long long)(bits & MASK(taValueBits(kind)));
}

// Returns nonzero when the pattern is a signed kind's -0, every bit set.
int
taIsNegZero(TaKind kind, TaBits bits)
{
TaBits full;

    full = MASK(taWidth(kind));
    return ( taIsSigned(kind) && ((bits & full) == full) );
}

// Returns the pattern with -0 made +0, as a store or a test does it.
TaBits
taNormalize(TaKind kind, TaBits bits)
{
    if( taIsNegZero(kind, bits) )
    {
        return 0;
    }
    return ( bits & MASK(taWidth(kind)) );
}

// Returns a signed pattern widened to 36 bits by copying its sign, which is
// how the machine keeps a ones' complement value when it widens one.
static TaBits
taSignExtend(TaKind kind, TaBits bits)
{
int width;

    width = taWidth(kind);
    bits = (bits & MASK(width));
    if( taIsSigned(kind) && ((bits >> (width - 1)) & 1) )
    {
        bits = (bits | (~MASK(width)));
    }
    return ( bits & MASK(36) );
}

// Returns the value v reduced modulo 2^bits, as a conversion to an unsigned
// kind does.
static TaBits
taModulo(long long v, int bits)
{
long long modulus;
long long r;

    modulus = ((long long)1 << bits);
    r = (v % modulus);
    if( r < 0 )
    {
        r = (r + modulus);
    }
    return (TaBits)r;
}

// Converts a pattern from one kind to another, as the C conversion does.
TaBits
taConvert(TaKind fromKind, TaBits bits, TaKind toKind)
{
long long value;
TaBits result;
int toWidth;

    toWidth = taWidth(toKind);
    // To and from __word, the bits.
    if( fromKind == TA_W18 )
    {
        bits = (bits & MASK(18));
        if( (toKind == TA_W18) || (toKind == TA_S18) )
        {
            return bits;
        }
        if( (toKind == TA_S9) || (toKind == TA_U9) )
        {
            return ( bits & MASK(9) );
        }
        if( toKind == TA_U17 )
        {
            return ( bits & MASK(17) );
        }
        return bits;
    }
    if( toKind == TA_W18 )
    {
        if( taIsSigned(fromKind) )
        {
            return ( taSignExtend(fromKind, bits) & MASK(18) );
        }
        return ( (TaBits)taToValue(fromKind, bits) & MASK(18) );
    }
    value = taToValue(fromKind, bits);
    // To an unsigned kind, the value modulo 2^n.
    if( !taIsSigned(toKind) )
    {
        return taModulo(value, taValueBits(toKind));
    }
    // A -0 stays -0, as a sign-copying widening keeps it.
    // To a signed kind otherwise, the value when it fits, else the low bits
    // of the source pattern, so an unsigned 0777777 made an int is -0.
    if( taIsNegZero(fromKind, bits) )
    {
        return MASK(toWidth);
    }
    if( taFromValue(toKind, value, &result) )
    {
        return result;
    }
    if( taIsSigned(fromKind) )
    {
        return ( taSignExtend(fromKind, bits) & MASK(toWidth) );
    }
    return ( (TaBits)value & MASK(toWidth) );
}

// Applies a unary operator, TA_NEG or TA_COMPL.
TaBits
taUnary(TaOp op, TaKind kind, TaBits bits)
{
TaBits full;
long long value;

    full = MASK(taWidth(kind));
    if( taIsSigned(kind) || (kind == TA_W18) )
    {
        // On the ones' complement kinds negation is the complement (cma).
        return ( (~bits) & full );
    }
    value = taToValue(kind, bits);
    if( op == TA_NEG )
    {
        return taModulo(-value, taValueBits(kind));
    }
    return ( (~(TaBits)value) & MASK(taValueBits(kind)) );
}

// Returns the ones' complement sum with the end-around carry, -0 left as it
// falls.
static TaBits
taAddRaw(TaBits a, TaBits b, int width)
{
TaBits sum;
TaBits full;

    full = MASK(width);
    sum = ((a & full) + (b & full));
    if( sum > full )
    {
        sum = ((sum & full) + 1);
    }
    return ( sum & full );
}

// Returns the pattern of a signed kind's value v.
// When v is out of range it is wrapped to its magnitude bits and *statusP
// is set to TA_OVERFLOW.
static TaBits
taSignedWrap(TaKind kind, long long v, TaStatus *statusP)
{
long long max;
long long magnitude;
TaBits bits;

    max = taMaxValue(kind);
    if( (v > max) || (v < -max) )
    {
        *statusP = TA_OVERFLOW;
        magnitude = (v < 0)?-v:v;
        magnitude = (long long)((TaBits)magnitude & (TaBits)max);
        v = (v < 0)?-magnitude:magnitude;
    }
    if( !taFromValue(kind, v, &bits) )
    {
        bits = 0;
    }
    return bits;
}

// Applies a binary operator other than a shift.
// *statusP is TA_OVERFLOW when the result overflowed, TA_DIVZERO on a
// division by zero, and TA_OK otherwise.
TaBits
taBinary(TaOp op, TaKind kind, TaBits a, TaBits b, TaStatus *statusP)
{
int width;
TaBits full;
TaBits result;
long long va;
long long vb;
long long sum;

    *statusP = TA_OK;
    width = taWidth(kind);
    full = MASK(width);
    a = (a & full);
    b = (b & full);
    va = taToValue(kind, a);
    vb = taToValue(kind, b);

    switch( op )
    {
    case TA_AND:
        return ( a & b );
    case TA_OR:
        return ( a | b );
    case TA_XOR:
        return ( a ^ b );
    default:
        break;
    }

    if( ((op == TA_DIV) || (op == TA_MOD)) && (vb == 0) )
    {
        *statusP = TA_DIVZERO;
        return 0;
    }

    if( !taIsSigned(kind) )
    {
        switch( op )
        {
        case TA_ADD:
            return taModulo((va + vb), taValueBits(kind));
        case TA_SUB:
            return taModulo((va - vb), taValueBits(kind));
        case TA_MUL:
            // 36-bit operands can overflow the host, so the product is
            // reduced in two steps.
            // The host's product modulo 2^64 keeps the low 36 bits exact.
            return taModulo((long long)(((unsigned long long)va * (unsigned long long)vb) & MASK(taValueBits(kind))), taValueBits(kind));
        case TA_DIV:
            return (TaBits)(va / vb);
        case TA_MOD:
            return (TaBits)(va % vb);
        default:
            return 0;
        }
    }

    switch( op )
    {
    case TA_ADD:
        sum = (va + vb);
        if( (sum > taMaxValue(kind)) || (sum < -taMaxValue(kind)) )
        {
            *statusP = TA_OVERFLOW;
        }
        result = taAddRaw(a, b, width);
        if( result == full )
        {
            result = 0;
        }
        return result;
    case TA_SUB:
        sum = (va - vb);
        if( (sum > taMaxValue(kind)) || (sum < -taMaxValue(kind)) )
        {
            *statusP = TA_OVERFLOW;
        }
        // sub is complement, add, complement, so only (-0) - (+0) gives -0.
        return ( (~taAddRaw(((~a) & full), b, width)) & full );
    case TA_MUL:
        if( (width == 36) && (va != 0) && (((vb > 0)?vb:-vb) > (taMaxValue(kind) / ((va > 0)?va:-va))) )
        {
            // Out of range for a 36-bit result, and too wide to form on
            // the host.
            // The wrapped magnitude is the low 35 bits.
            *statusP = TA_OVERFLOW;
            sum = (long long)(((unsigned long long)((va > 0)?va:-va) * (unsigned long long)((vb > 0)?vb:-vb)) & MASK(35));
            if( ((va < 0) != (vb < 0)) )
            {
                sum = -sum;
            }
            return taSignedWrap(kind, sum, statusP);
        }
        return taSignedWrap(kind, (va * vb), statusP);
    case TA_DIV:
        return taSignedWrap(kind, (va / vb), statusP);
    case TA_MOD:
        return taSignedWrap(kind, (va % vb), statusP);
    default:
        return 0;
    }
}

// Returns a shifted by count places, count already checked by the caller.
TaBits
taShift(TaOp op, TaKind kind, TaBits a, long long count)
{
int width;
int valueBits;
TaBits full;
TaBits magMask;
TaBits mag;
int negative;

    width = taWidth(kind);
    full = MASK(width);
    a = (a & full);
    if( count < 0 )
    {
        count = 0;
    }
    if( count > 63 )
    {
        count = 63;
    }
    if( !taIsSigned(kind) )
    {
        valueBits = taValueBits(kind);
        if( count >= valueBits )
        {
            return 0;
        }
        if( op == TA_SHL )
        {
            return ( (a << count) & MASK(valueBits) );
        }
        return ( (a & MASK(valueBits)) >> count );
    }

    // sal and sar move the magnitude bits and fill with the sign, so a
    // negative number shifts the complement of its magnitude.
    // -1 >> 1 is -0.
    magMask = MASK(width - 1);
    negative = (int)((a >> (width - 1)) & 1);
    mag = negative?((~a) & magMask):(a & magMask);
    if( count >= (width - 1) )
    {
        mag = 0;
    }
    else if( op == TA_SHL )
    {
        mag = ((mag << count) & magMask);
    }
    else
    {
        mag = (mag >> count);
    }
    return ( negative?((~mag) & full):mag );
}

// Compares two patterns of one kind by value, -0 equal to +0.
// Returns -1, 0 or 1 as a is less than, equal to or greater than b.
int
taCompare(TaKind kind, TaBits a, TaBits b)
{
long long va;
long long vb;

    va = taToValue(kind, a);
    vb = taToValue(kind, b);
    if( va < vb )
    {
        return -1;
    }
    if( va > vb )
    {
        return 1;
    }
    return 0;
}
