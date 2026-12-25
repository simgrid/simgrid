# -*- coding: utf-8 -*-
#
# Configuration file for the Sphinx documentation builder.
#
# This file does only contain a selection of the most common options. For a
# full list see the documentation:
# http://www.sphinx-doc.org/en/master/config

# -- Path setup --------------------------------------------------------------

# If extensions (or modules to document with autodoc) are in another directory,
# add these directories to sys.path here. If the directory is relative to the
# documentation root, use os.path.abspath to make it absolute, like shown here.
#
import os
import subprocess

# Search for our extensions too
import sys
sys.path.append(os.path.abspath('_ext'))

# -- Run doxygen on readthedocs.org ------------------------------------------

read_the_docs_build = os.environ.get('READTHEDOCS', None) == 'True'

if read_the_docs_build:
    subprocess.call('pwd', shell=True) # should be in docs/source
    subprocess.call('doxygen', shell=True)

# -- Project information -----------------------------------------------------

project = u'SimGrid'
copyright = u'2002-2025, The SimGrid Team'
author = u'The SimGrid Team'

# The short X.Y version
version = u'4.1.1'

# -- General configuration ---------------------------------------------------

# If your documentation needs a minimal Sphinx version, state it here.
#
# needs_sphinx = '1.0'

# Add any Sphinx extension module names here, as strings. They can be
# extensions coming with Sphinx (named 'sphinx.ext.*') or your custom
# ones.
extensions = [
    'sphinx.ext.todo',
    'breathe',
    'javadomain',
    'sphinx.ext.autodoc',
    'sphinx.ext.autosummary',
    'sphinx.ext.intersphinx',
    'sphinx.ext.mathjax',
    'sphinx_tabs.tabs',
    'sphinx_copybutton',
    'showfile',
]

todo_include_todos = True

# Setup the breath extension
breathe_projects = {'simgrid': '../build/xml'}
breathe_default_project = "simgrid"

# Java domain: reuses the same Doxygen XML output as breathe, since the same
# `doxygen` run (configured to also parse src/bindings/java/) produces both.
javadomain_xml_dir = os.path.join(os.path.dirname(__file__), '../build/xml')

# Setup the copybutton extension
copybutton_prompt_text = r">>> |\.\.\. |\$ |In \[\d*\]: | {2,5}\.\.\.: | {5,8}: "
copybutton_prompt_is_regexp = True

# Generate a warning for all a cross-reference (such as :func:`myfunc`) that cannot be found
nitpicky = True
CPP_IDENTIFIER = 'cpp:identifier'
PY_CLASS       = 'py:class'
nitpick_ignore = [
  (CPP_IDENTIFIER, 'boost'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Activity>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Actor>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Barrier>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Comm>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<ConditionVariable>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Exec>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Io>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Mutex>'),
  (CPP_IDENTIFIER, 'boost::intrusive_ptr<Semaphore>'),
  (CPP_IDENTIFIER, 'kernel'),
  (CPP_IDENTIFIER, 'kernel::activity'),
  (CPP_IDENTIFIER, 'kernel::activity::ActivityImplPtr'),
  (CPP_IDENTIFIER, 'kernel::activity::CommImpl'),
  (CPP_IDENTIFIER, 'kernel::activity::CommImplPtr'),
  (CPP_IDENTIFIER, 'kernel::actor'),
  (CPP_IDENTIFIER, 'kernel::actor::ActorCodeFactory'),
  (CPP_IDENTIFIER, 'kernel::actor::ActorImpl'),
  (CPP_IDENTIFIER, 'kernel::profile'),
  (CPP_IDENTIFIER, 'kernel::profile::Profile'),
  (CPP_IDENTIFIER, 'kernel::resource'),
  (CPP_IDENTIFIER, 'kernel::resource::Action'),
  (CPP_IDENTIFIER, 'kernel::resource::Action::State'),
  (CPP_IDENTIFIER, 'kernel::resource::LinkImpl'),
  (CPP_IDENTIFIER, 'kernel::resource::NetworkAction'),
  (CPP_IDENTIFIER, 'kernel::resource::SplitDuplexLinkImpl'),
  (CPP_IDENTIFIER, 'kernel::resource::StandardLinkImpl'),
  (CPP_IDENTIFIER, 'kernel::routing'),
  (CPP_IDENTIFIER, 'kernel::routing::NetPoint'),
  (CPP_IDENTIFIER, 'ns3'),
  (CPP_IDENTIFIER, 'ns3::Ptr<ns3::Node>'),
  (CPP_IDENTIFIER, 'ns3::Node'),
  (CPP_IDENTIFIER, 's4u'),
  (CPP_IDENTIFIER, 's4u_Actor'),
  (CPP_IDENTIFIER, 's4u_Barrier'),
  (CPP_IDENTIFIER, 's4u_Comm'),
  (CPP_IDENTIFIER, 's4u_ConditionVariable'),
  (CPP_IDENTIFIER, 's4u_Disk'),
  (CPP_IDENTIFIER, 's4u_Exec'),
  (CPP_IDENTIFIER, 's4u_File'),
  (CPP_IDENTIFIER, 's4u_Host'),
  (CPP_IDENTIFIER, 's4u_Link'),
  (CPP_IDENTIFIER, 's4u_Mailbox'),
  (CPP_IDENTIFIER, 's4u_Mutex'),
  (CPP_IDENTIFIER, 's4u_NetZone'),
  (CPP_IDENTIFIER, 's4u_Semaphore'),
  (CPP_IDENTIFIER, 's4u_VM'),
  (CPP_IDENTIFIER, 's4u_VirtualMachine'),
  (CPP_IDENTIFIER, 'simgrid'),
  (CPP_IDENTIFIER, 'simgrid::instr'),
  (CPP_IDENTIFIER, 'simgrid::s4u'),
  (CPP_IDENTIFIER, 'simgrid::s4u::Activity_T<Comm>'),
  (CPP_IDENTIFIER, 'simgrid::s4u::Activity_T<Exec>'),
  (CPP_IDENTIFIER, 'simgrid::s4u::Activity_T<Io>'),
  (CPP_IDENTIFIER, 'simgrid::s4u::this_actor'),
  (CPP_IDENTIFIER, 'simgrid::xbt'),
  (CPP_IDENTIFIER, 'size_t'),
  (CPP_IDENTIFIER, 'ssize_t'),
  (CPP_IDENTIFIER, 'this_actor'),
  (CPP_IDENTIFIER, 'uint64_t'),
  (CPP_IDENTIFIER, 'xbt'),
  (CPP_IDENTIFIER, 'xbt_dynar_s'),
  (CPP_IDENTIFIER, 'xbt::Extendable<Activity>'),
  (CPP_IDENTIFIER, 'xbt::Extendable<Actor>'),
  (CPP_IDENTIFIER, 'xbt::Extendable<Disk>'),
  (CPP_IDENTIFIER, 'xbt::Extendable<File>'),
  (CPP_IDENTIFIER, 'xbt::Extendable<Host>'),
  (CPP_IDENTIFIER, 'xbt::Extendable<Link>'),
  (CPP_IDENTIFIER, 'xbt::signal<void()>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Actor const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Actor&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Comm const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Comm const&, bool is_sender)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Disk const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Disk&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Exec const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Host const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Host&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Link const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(Link&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(NetZone const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(VirtualMachine const&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(const Actor&, const Host &previous_location)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(double)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(kernel::resource::NetworkAction&)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(kernel::resource::NetworkAction&, kernel::resource::Action::State)>'),
  (CPP_IDENTIFIER, 'xbt::signal<void(void)>'),

  # Python standard types used in the signatures generated by pybind11
  (PY_CLASS, 'collections.abc.Callable'),
  (PY_CLASS, 'collections.abc.Mapping'),
  (PY_CLASS, 'collections.abc.Sequence'),
]

# Configure the showfile API-link extension
showfile_hints = {
    'Mailbox': 'Mailbox',
    'mbox': 'Mailbox',
    'mb_in': 'Mailbox',
    'mb_out': 'Mailbox',
}

# For cross-ref generation
primary_domain = 'cpp'

# Add any paths that contain templates here, relative to this directory.
templates_path = ['_templates']

# The suffix(es) of source filenames.
# You can specify multiple suffix as a list of string: ['.rst', '.md']
source_suffix = '.rst'

# The master toctree document.
master_doc = 'index'

# The language for content autogenerated by Sphinx. Refer to documentation
# for a list of supported languages.
#
# This is also used if you do content translation via gettext catalogs.
# Usually you set "language" from the command line for these cases.
language = "en"

# List of patterns, relative to source directory, that match files and
# directories to ignore when looking for source files.
# This pattern also affects html_static_path and html_extra_path .
exclude_patterns = []

# The name of the Pygments (syntax highlighting) style to use.
pygments_style = 'sphinx'

# -- Options for HTML output -------------------------------------------------

# The theme to use for HTML and HTML Help pages.  See the documentation for
# a list of builtin themes.
#
html_theme = 'sphinx_rtd_theme'

# Theme options are theme-specific and customize the look and feel of a theme
# further.  For a list of options available for each theme, see the
# documentation.
#
html_theme_options = {
    'navigation_depth': 4,
    'sticky_navigation': True,
    'includehidden': True,
}

# Add any paths that contain custom static files (such as style sheets) here,
# relative to this directory. They are copied after the builtin static files,
# so a file named "default.css" will overwrite the builtin "default.css".
html_static_path = ['_static']

# Custom sidebar templates, must be a dictionary that maps document names
# to template names.
#
# The default sidebars (for documents that don't match any pattern) are
# defined by theme itself.  Builtin themes are using these templates by
# default: ``['localtoc.html', 'relations.html', 'sourcelink.html',
# 'searchbox.html']``.
#
# html_sidebars = {'**': ['localtoc.html', 'relations.html', 'searchbox.html']}

# -- Options for HTMLHelp output ---------------------------------------------

# Output file base name for HTML help builder.
htmlhelp_basename = 'simgrid-doc'

# -- Options for GitLab integration ------------------------------------------

html_context = {
    "display_gitlab": True,  # Integrate Gitlab
    "gitlab_host": "framagit.org",
    "gitlab_user": "simgrid",
    "gitlab_repo": "simgrid",
    "gitlab_version": "master",  # Version
    "conf_py_path": "/docs/source/",  # Path in the checkout to the docs root
}

html_css_files = [
    'css/custom.css',
]

# -- Other options
