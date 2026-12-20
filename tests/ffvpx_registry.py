"""Enumerate the public codec registry in a separate Linux process per library."""
import ctypes as c
import sys


class AVCodec(c.Structure):
    _fields_ = [('name', c.c_char_p)]


if __name__ == '__main__':
    lib = c.CDLL(sys.argv[1])
    lib.av_codec_iterate.argtypes = [c.POINTER(c.c_void_p)]
    lib.av_codec_iterate.restype = c.POINTER(AVCodec)
    lib.av_codec_is_decoder.argtypes = [c.POINTER(AVCodec)]
    state = c.c_void_p()
    while codec := lib.av_codec_iterate(c.byref(state)):
        print('decode' if lib.av_codec_is_decoder(codec) else 'encode',
              codec.contents.name.decode('ascii'))
